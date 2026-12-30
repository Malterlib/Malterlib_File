// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_File_FileBeneath.h"

#ifdef DPlatformFamily_Windows
#include <Mib/Core/PlatformSpecific/Windows>
#include <Mib/Core/PlatformSpecific/WindowsError>
#include <Mib/Core/PlatformSpecific/WindowsFilePath>
#include <Mib/Core/PlatformSpecific/WindowsOptional>
#include <Mib/Core/PlatformSpecific/WindowsUnixPermissions>

namespace NMib::NFile
{
	using namespace NMib::NStr;
	using namespace NMib::NContainer;

	namespace
	{
		constexpr NTSTATUS gc_Status_NotSupported = NTSTATUS(0xC00000BB);
		constexpr NTSTATUS gc_Status_InvalidParameter = NTSTATUS(0xC000000D);
		constexpr NTSTATUS gc_Status_InvalidInfoClass = NTSTATUS(0xC0000003);
		constexpr NTSTATUS gc_Status_NameInvalid = NTSTATUS(0xC0000033);
		constexpr NTSTATUS gc_Status_NameNotFound = NTSTATUS(0xC0000034);
		constexpr NTSTATUS gc_Status_NameCollision = NTSTATUS(0xC0000035);
		constexpr NTSTATUS gc_Status_PathNotFound = NTSTATUS(0xC000003A);
		constexpr NTSTATUS gc_Status_DeletePending = NTSTATUS(0xC0000056);
		constexpr NTSTATUS gc_Status_FileIsADirectory = NTSTATUS(0xC00000BA);
		constexpr NTSTATUS gc_Status_NotADirectory = NTSTATUS(0xC0000103);
		constexpr NTSTATUS gc_Status_ReparseTagNotHandled = NTSTATUS(0xC0000279);
		constexpr NTSTATUS gc_Status_ReparsePointNotResolved = NTSTATUS(0xC0000280);
		constexpr NTSTATUS gc_Status_ReparsePointEncountered = NTSTATUS(0xC000050B);

		// Fail instead of following a link. Windows also checks a directory that was turned into a junction after it was opened.
		constexpr ULONG gc_ObjectAttribute_DontReparse = 0x1000;

		constexpr int gc_FileInformation_Rename = 10;
		constexpr int gc_FileInformation_RenameEx = 65;

		constexpr DWORD gc_Rename_ReplaceIfExists = 0x1;
		constexpr DWORD gc_Rename_PosixSemantics = 0x2;
		constexpr DWORD gc_Rename_IgnoreReadOnly = 0x40;

		constexpr DWORD gc_ShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

		// NTFS, ReFS and FAT limit names to this many UTF-16 code units.
		constexpr umint gc_MaxNameLength = 255;

		constexpr umint gc_MaxTemporaryFileAttempts = 1000;
		constexpr umint gc_MaxIoSize = umint(1) << 30;

		constinit NAtomic::TCAtomic<uint64> g_iTemporaryFile = 0;

		struct CHandle
		{
			CHandle() = default;
			explicit CHandle(HANDLE _pHandle);
			CHandle(CHandle &&_Other);
			~CHandle();

			CHandle &operator = (CHandle &&_Other);

			void f_Close();

			HANDLE m_pHandle = nullptr;
		};

		CHandle::CHandle(HANDLE _pHandle)
			: m_pHandle(_pHandle == INVALID_HANDLE_VALUE ? nullptr : _pHandle)
		{
		}

		CHandle::CHandle(CHandle &&_Other)
			: m_pHandle(fg_Exchange(_Other.m_pHandle, nullptr))
		{
		}

		CHandle::~CHandle()
		{
			f_Close();
		}

		CHandle &CHandle::operator = (CHandle &&_Other)
		{
			if (this != &_Other)
			{
				f_Close();
				m_pHandle = fg_Exchange(_Other.m_pHandle, nullptr);
			}

			return *this;
		}

		void CHandle::f_Close()
		{
			if (m_pHandle)
				CloseHandle(m_pHandle);

			m_pHandle = nullptr;
		}

		CStr fg_StatusStr(NTSTATUS _Status)
		{
			return NMib::NPlatform::fg_Win32_GetLastErrorStr(NLocal::g_OptionalFunctions.m_fRtlNtStatusToDosError(_Status));
		}

		CStr fg_LastErrorStr()
		{
			return NMib::NPlatform::fg_Win32_GetLastErrorStr(GetLastError());
		}

		bool fg_IsMissing(NTSTATUS _Status)
		{
			return _Status == gc_Status_NameNotFound || _Status == gc_Status_PathNotFound;
		}

		// A link, or something else that has no content of its own, such as a socket.
		bool fg_IsRedirected(NTSTATUS _Status)
		{
			return _Status == gc_Status_ReparsePointEncountered || _Status == gc_Status_ReparsePointNotResolved || _Status == gc_Status_ReparseTagNotHandled;
		}

		/// Opens or creates one entry of an open directory. The name can't be a path, since the functions of this file split paths first.
		/// With FILE_OPEN_REPARSE_POINT a link is opened itself, otherwise the open fails for it.
		NTSTATUS fg_OpenAt(CHandle &o_File, HANDLE _pDirectory, CWStr const &_Name, ACCESS_MASK _Access, ULONG _Options, ULONG _Disposition = FILE_OPEN)
		{
			// A colon separates the name of a file from that of a stream in it.
			if (_Name.f_IsEmpty() || umint(_Name.f_GetLen()) > gc_MaxNameLength || _Name.f_FindChar(':') >= 0)
				return gc_Status_NameInvalid;

			UNICODE_STRING Name;
			Name.Buffer = const_cast<PWSTR>(_Name.f_GetStr());
			Name.Length = USHORT(_Name.f_GetLen() * sizeof(ch16));
			Name.MaximumLength = Name.Length;

			OBJECT_ATTRIBUTES Attributes;
			InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | gc_ObjectAttribute_DontReparse, _pDirectory, nullptr);

			auto fOpen = [&](ULONG _OpenOptions) -> NTSTATUS
				{
					IO_STATUS_BLOCK IoStatus;
					HANDLE pFile = nullptr;
					NTSTATUS Status = NLocal::g_OptionalFunctions.m_fNtCreateFile
						(
							&pFile
							, _Access | SYNCHRONIZE | FILE_READ_ATTRIBUTES
							, &Attributes
							, &IoStatus
							, nullptr
							, FILE_ATTRIBUTE_NORMAL
							, gc_ShareAll
							, _Disposition
							, _OpenOptions | FILE_SYNCHRONOUS_IO_NONALERT
							, nullptr
							, 0
						)
					;
					if (Status >= 0)
						o_File = CHandle(pFile);

					return Status;
				}
			;

			NTSTATUS Status = fOpen(_Options);
			if (Status != gc_Status_InvalidParameter)
				return Status;

			// Windows before version 1607 of Windows 10 doesn't know the attribute. Open the entry itself there, and refuse all reparse points.
			Attributes.Attributes = OBJ_CASE_INSENSITIVE;
			Status = fOpen(_Options | FILE_OPEN_REPARSE_POINT);
			if (Status < 0 || (_Options & FILE_OPEN_REPARSE_POINT))
				return Status;

			NMib::NPlatform::CUnixPermissionsFile File;
			if (File.f_Borrow(o_File.m_pHandle, _Access) != ERROR_SUCCESS || File.f_IsReparsePoint())
			{
				o_File.f_Close();
				return gc_Status_ReparsePointEncountered;
			}

			return Status;
		}

		EFileBeneathType fg_TypeFromAttributes(DWORD _Attributes, DWORD _ReparseTag)
		{
			if (_Attributes & FILE_ATTRIBUTE_REPARSE_POINT)
			{
				if (IsReparseTagNameSurrogate(_ReparseTag))
					return EFileBeneathType::mc_Other;

				constexpr DWORD c_LinuxFifo = 0x80000024;
				constexpr DWORD c_LinuxCharacterDevice = 0x80000025;
				constexpr DWORD c_LinuxBlockDevice = 0x80000026;

				switch (_ReparseTag)
				{
				case IO_REPARSE_TAG_AF_UNIX:
				case IO_REPARSE_TAG_APPEXECLINK:
				case c_LinuxFifo:
				case c_LinuxCharacterDevice:
				case c_LinuxBlockDevice:
					return EFileBeneathType::mc_Other;
				}

				// Other reparse points, such as those of cloud storage and deduplication, are files and directories with content.
			}

			return (_Attributes & FILE_ATTRIBUTE_DIRECTORY) ? EFileBeneathType::mc_Directory : EFileBeneathType::mc_File;
		}

		DWORD fg_GetTypeOfOpen(HANDLE _pFile, EFileBeneathType &o_Type)
		{
			// Handles file systems, such as FAT, that don't know reparse points.
			NMib::NPlatform::CUnixPermissionsFile File;
			if (DWORD Error = File.f_Borrow(_pFile, FILE_READ_ATTRIBUTES))
				return Error;

			o_Type = fg_TypeFromAttributes(File.m_Attributes, File.m_ReparseTag);

			return ERROR_SUCCESS;
		}

		// The long form allows paths of any length, and names such as "con" that otherwise mean a device.
		CWStr fg_ToWindowsPath(CStr const &_Path)
		{
			if (!_Path.f_StartsWith("//./Volume{"))
				return NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path, true);

			// A volume can be given by its own name, as "//./Volume{...}". That alone names the device, so its root directory needs a slash.
			CStr Path = "//?/" + _Path.f_Extract(4);
			if (Path.f_EndsWith("}") && Path.f_Extract(4).f_FindChar('/') < 0)
				Path += "/";

			return Path.f_ReplaceChar('/', '\\');
		}

		/// The directories above the root are trusted, but the root itself can be a name in a directory someone else writes, so a link there
		/// isn't followed.
		CHandle fg_OpenRoot(CStr const &_Root, DWORD _Access)
		{
			if (!NLocal::g_OptionalFunctions.m_fNtCreateFile || !NLocal::g_OptionalFunctions.m_fNtSetInformationFile || !NLocal::g_OptionalFunctions.m_fRtlNtStatusToDosError)
				DMibErrorFile("This version of Windows has no file access below an open directory");

			CStr Root = _Root;
			while (Root.f_GetLen() > 1 && Root.f_EndsWith("/"))
				Root = Root.f_Left(Root.f_GetLen() - 1);

			CStr Name = Root.f_GetLen() > 1 ? CFile::fs_GetFile(Root) : CStr();
			if (Name == "." || Name == "..")
				DMibErrorFile("The directory '{}' doesn't end in a name, so it can't be opened without following links"_f << _Root);

			CWStr WindowsRoot = fg_ToWindowsPath(Root);
			auto fOpen = [&](DWORD _Flags) -> CHandle
				{
					CHandle Handle(CreateFileW(WindowsRoot, _Access | FILE_READ_ATTRIBUTES, gc_ShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | _Flags, nullptr));
					if (!Handle.m_pHandle)
						DMibErrorFile("Failed to open the directory '{}': {}"_f << _Root << fg_LastErrorStr());

					return Handle;
				}
			;

			CHandle Handle = fOpen(FILE_FLAG_OPEN_REPARSE_POINT);

			NMib::NPlatform::CUnixPermissionsFile File;
			if (DWORD Error = File.f_Borrow(Handle.m_pHandle, _Access))
				DMibErrorFile("Failed to check the directory '{}': {}"_f << _Root << NMib::NPlatform::fg_Win32_GetLastErrorStr(Error));

			if (fg_TypeFromAttributes(File.m_Attributes, File.m_ReparseTag) != EFileBeneathType::mc_Directory)
				DMibErrorFile("Failed to open the directory '{}': {}"_f << _Root << NMib::NPlatform::fg_Win32_GetLastErrorStr(ERROR_DIRECTORY));

			if (File.f_IsReparsePoint())
			{
				// Let the driver that owns the reparse point provide the content of the directory.
				CHandle Content = fOpen(0);
				if (!File.f_IsSameFile(Content.m_pHandle))
					DMibErrorFile("The directory '{}' was replaced while it was opened"_f << _Root);

				return Content;
			}

			return Handle;
		}

		[[noreturn]] void fg_ThrowOpenDirectory(CStr const &_Root, TCVector<CStr> const &_Components, umint _iComponent, NTSTATUS _Status)
		{
			DMibErrorFile
				(
					"Failed to open the directory '{}' under '{}' without following links: {}"_f
					<< CStr::fs_Join(TCVector<CStr>(_Components.f_GetArray(), _iComponent + 1), "/")
					<< _Root
					<< fg_StatusStr(_Status)
				)
			;
		}

		/// Opens _Root and the first _nComponents directories below it, and returns the last one with _Access. With _bCreate, creates missing
		/// directories below _Root.
		CHandle fg_OpenDirectory(CStr const &_Root, TCVector<CStr> const &_Components, umint _nComponents, bool _bCreate, DWORD _Access = FILE_READ_ATTRIBUTES)
		{
			CHandle Current = fg_OpenRoot(_Root, _nComponents ? FILE_READ_ATTRIBUTES : _Access);

			for (umint iComponent = 0; iComponent < _nComponents; ++iComponent)
			{
				CWStr Component = _Components[iComponent];
				DWORD Access = iComponent + 1 == _nComponents ? _Access : FILE_READ_ATTRIBUTES;

				CHandle Next;
				NTSTATUS Status = fg_OpenAt(Next, Current.m_pHandle, Component, Access, FILE_DIRECTORY_FILE);
				if (_bCreate && Status == gc_Status_NameNotFound)
				{
					// Another process can create the directory first.
					Status = fg_OpenAt(Next, Current.m_pHandle, Component, Access, FILE_DIRECTORY_FILE, FILE_OPEN_IF);
					if (Status < 0 && !fg_IsRedirected(Status))
						DMibErrorFile("Failed to create '{}' under '{}': {}"_f << _Components[iComponent] << _Root << fg_StatusStr(Status));
				}

				if (Status < 0)
					fg_ThrowOpenDirectory(_Root, _Components, iComponent, Status);

				Current = fg_Move(Next);
			}

			return Current;
		}

		/// Calls _fOnEntry for each entry except "." and "..". The handle needs FILE_LIST_DIRECTORY.
		template <typename tf_FOnEntry>
		void fg_List(HANDLE _pDirectory, CStr const &_Description, tf_FOnEntry &&_fOnEntry)
		{
			TCVector<uint64> Buffer;
			Buffer.f_SetLen(8192);

			for (bool bFirst = true;; bFirst = false)
			{
				if (!GetFileInformationByHandleEx(_pDirectory, bFirst ? FileFullDirectoryRestartInfo : FileFullDirectoryInfo, Buffer.f_GetArray(), DWORD(Buffer.f_GetLen() * sizeof(uint64))))
				{
					// The root of a volume has no "." entry, so an empty one has nothing to list.
					DWORD Error = GetLastError();
					if (Error == ERROR_NO_MORE_FILES || (bFirst && Error == ERROR_FILE_NOT_FOUND))
						return;

					DMibErrorFile("Failed to list '{}': {}"_f << _Description << NMib::NPlatform::fg_Win32_GetLastErrorStr(Error));
				}

				uint8 const *pData = reinterpret_cast<uint8 const *>(Buffer.f_GetArray());
				while (true)
				{
					auto &Entry = *reinterpret_cast<FILE_FULL_DIR_INFO const *>(pData);
					CWStr Name(Entry.FileName, aint(Entry.FileNameLength / sizeof(ch16)));

					// The field for the size of the extended attributes holds the tag of a reparse point.
					if (Name != u"." && Name != u"..")
						_fOnEntry(Name, fg_TypeFromAttributes(Entry.FileAttributes, Entry.EaSize));

					if (!Entry.NextEntryOffset)
						break;

					pData += Entry.NextEntryOffset;
				}
			}
		}

		// The name goes away at once, also while others have the file open. File systems without support for that, such as FAT, keep it until all
		// close it, and refuse to delete a read-only file.
		bool fg_DeleteOpen(HANDLE _pFile)
		{
			if (NMib::NPlatform::fg_SetPosixDeleteDisposition(_pFile))
				return true;

			DWORD Error = GetLastError();
			if (Error != ERROR_INVALID_PARAMETER && Error != ERROR_NOT_SUPPORTED && Error != ERROR_INVALID_FUNCTION)
				return false;

			FILE_DISPOSITION_INFO Disposition{.DeleteFile = TRUE};
			return SetFileInformationByHandle(_pFile, FileDispositionInfo, &Disposition, sizeof(Disposition)) != FALSE;
		}

		// Windows refuses to rename into a directory that was turned into a junction after it was opened, as it refuses to open files below it.
		NTSTATUS fg_RenameOpen(HANDLE _pFile, HANDLE _pToDirectory, CWStr const &_ToName, bool _bNoReplace)
		{
			umint nNameBytes = _ToName.f_GetLen() * sizeof(ch16);
			umint nBytes = sizeof(FILE_RENAME_INFO) + nNameBytes;
			TCVector<umint> Buffer;
			Buffer.f_SetLen((nBytes + sizeof(umint) - 1) / sizeof(umint));

			auto &Information = *reinterpret_cast<FILE_RENAME_INFO *>(Buffer.f_GetArray());
			Information.RootDirectory = _pToDirectory;
			Information.FileNameLength = DWORD(nNameBytes);
			NMemory::fg_MemCopy(Information.FileName, _ToName.f_GetStr(), nNameBytes);

			auto fRename = [&](int _Class) -> NTSTATUS
				{
					IO_STATUS_BLOCK IoStatus;
					return NLocal::g_OptionalFunctions.m_fNtSetInformationFile(_pFile, &IoStatus, &Information, ULONG(nBytes), FILE_INFORMATION_CLASS(_Class));
				}
			;

			if (!_bNoReplace)
			{
				// Replaces a link itself, also one to a directory. File systems without POSIX semantics refuse to replace those.
				Information.Flags = gc_Rename_ReplaceIfExists | gc_Rename_PosixSemantics | gc_Rename_IgnoreReadOnly;
				NTSTATUS Status = fRename(gc_FileInformation_RenameEx);
				if (Status != gc_Status_InvalidParameter && Status != gc_Status_NotSupported && Status != gc_Status_InvalidInfoClass)
					return Status;
			}

			Information.Flags = 0;
			Information.ReplaceIfExists = !_bNoReplace;

			return fRename(gc_FileInformation_Rename);
		}

		// Returns false if the target exists and must not be replaced.
		bool fg_RenameAt(HANDLE _pFile, HANDLE _pToDirectory, CWStr const &_ToName, bool _bNoReplace, CStr const &_Description)
		{
			NTSTATUS Status = fg_RenameOpen(_pFile, _pToDirectory, _ToName, _bNoReplace);
			if (Status >= 0)
				return true;

			if (_bNoReplace && Status == gc_Status_NameCollision)
				return false;

			DMibErrorFile("Failed to rename '{}': {}"_f << _Description << fg_StatusStr(Status));
		}

		void fg_DeleteRecursiveAt(HANDLE _pDirectory, CWStr const &_Name, CStr const &_Description, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort)
		{
			if (_fCheckAbort)
				_fCheckAbort();

			CHandle Entry;
			NTSTATUS Status = fg_OpenAt(Entry, _pDirectory, _Name, DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN_REPARSE_POINT);
			if (fg_IsMissing(Status) || Status == gc_Status_DeletePending)
				return;

			if (Status < 0)
				DMibErrorFile("Failed to open '{}': {}"_f << _Description << fg_StatusStr(Status));

			EFileBeneathType Type = EFileBeneathType::mc_None;
			if (DWORD Error = fg_GetTypeOfOpen(Entry.m_pHandle, Type))
				DMibErrorFile("Failed to check '{}': {}"_f << _Description << NMib::NPlatform::fg_Win32_GetLastErrorStr(Error));

			if (Type == EFileBeneathType::mc_Directory)
			{
				CHandle Directory;
				Status = fg_OpenAt(Directory, _pDirectory, _Name, FILE_LIST_DIRECTORY, FILE_DIRECTORY_FILE);
				if (Status < 0)
					DMibErrorFile("Failed to open '{}': {}"_f << _Description << fg_StatusStr(Status));

				TCVector<CWStr> Names;
				fg_List
					(
						Directory.m_pHandle
						, _Description
						, [&](CWStr const &_EntryName, EFileBeneathType _Type)
						{
							if (_fCheckAbort)
								_fCheckAbort();

							Names.f_Insert(_EntryName);
						}
					)
				;

				for (auto &Name : Names)
					fg_DeleteRecursiveAt(Directory.m_pHandle, Name, _Description / CStr(Name), _fCheckAbort);

				if (_fCheckAbort)
					_fCheckAbort();
			}

			if (!fg_DeleteOpen(Entry.m_pHandle))
				DMibErrorFile("Failed to delete '{}': {}"_f << _Description << fg_LastErrorStr());
		}

		void fg_SetAccount(HANDLE _pFile, CStr const &_Path, NMib::NPlatform::EUnixPermissionsClass _Class, CStr const &_Name)
		{
			if (_Name.f_IsEmpty() || !NMib::NPlatform::g_bUnixPermissions)
				return;

			// This opens the path again, and fails if that finds another file than the open one.
			if (DWORD Error = NMib::NPlatform::fg_UnixPermissions_SetAccount(fg_ToWindowsPath(_Path), true, _Class, _Name, _pFile))
			{
				DMibErrorFile
					(
						"Failed to change the {} of '{}' to '{}' ({})"_f
						<< (_Class == NMib::NPlatform::EUnixPermissionsClass::mc_User ? "owner" : "group")
						<< _Path
						<< _Name
						<< NMib::NPlatform::fg_UnixPermissions_GetErrorStr(Error)
					)
				;
			}
		}
	}

	EFileBeneathType CFileBeneath::fs_GetType(CStr const &_Root, CStr const &_RelativePath)
	{
		auto Components = fsp_SplitComponents(_RelativePath);

		CHandle Directory = fg_OpenRoot(_Root, FILE_READ_ATTRIBUTES);
		if (Components.f_IsEmpty())
			return EFileBeneathType::mc_Directory;

		// A missing directory, or one that is a link or a file, has nothing at the path that the other functions would open. A directory
		// that can't be opened for another reason, such as its permissions, hides what is in it, so that is an error.
		for (umint iComponent = 0; iComponent + 1 < Components.f_GetLen(); ++iComponent)
		{
			CHandle Next;
			NTSTATUS Status = fg_OpenAt(Next, Directory.m_pHandle, Components[iComponent], FILE_READ_ATTRIBUTES, FILE_DIRECTORY_FILE);
			if (fg_IsMissing(Status) || fg_IsRedirected(Status) || Status == gc_Status_NotADirectory)
				return EFileBeneathType::mc_None;

			if (Status < 0)
				fg_ThrowOpenDirectory(_Root, Components, iComponent, Status);

			Directory = fg_Move(Next);
		}

		CHandle Entry;
		NTSTATUS Status = fg_OpenAt(Entry, Directory.m_pHandle, Components.f_GetLast(), FILE_READ_ATTRIBUTES, FILE_OPEN_REPARSE_POINT);
		if (fg_IsMissing(Status) || Status == gc_Status_DeletePending)
			return EFileBeneathType::mc_None;

		if (Status < 0)
			DMibErrorFile("Failed to check '{}' under '{}': {}"_f << _RelativePath << _Root << fg_StatusStr(Status));

		EFileBeneathType Type = EFileBeneathType::mc_None;
		if (DWORD Error = fg_GetTypeOfOpen(Entry.m_pHandle, Type))
			DMibErrorFile("Failed to check '{}' under '{}': {}"_f << _RelativePath << _Root << NMib::NPlatform::fg_Win32_GetLastErrorStr(Error));

		return Type;
	}

	CByteVector CFileBeneath::fs_ReadFile(CStr const &_Root, CStr const &_RelativePath, uint64 _MaxSize)
	{
		auto Components = fs_SplitRelativePath(_RelativePath);
		if (Components.f_IsEmpty())
			DMibErrorFile("'{}' names the root itself, not a file"_f << _RelativePath);

		CStr Description = _Root / _RelativePath;
		auto Directory = fg_OpenDirectory(_Root, Components, Components.f_GetLen() - 1, false);

		CHandle File;
		NTSTATUS Status = fg_OpenAt(File, Directory.m_pHandle, Components.f_GetLast(), GENERIC_READ, FILE_NON_DIRECTORY_FILE);
		if (Status == gc_Status_FileIsADirectory || fg_IsRedirected(Status))
			DMibErrorFile("'{}' isn't a regular file"_f << Description);

		if (Status < 0)
			DMibErrorFile("Failed to open '{}' without following links: {}"_f << Description << fg_StatusStr(Status));

		LARGE_INTEGER FileSize;
		if (!GetFileSizeEx(File.m_pHandle, &FileSize))
			DMibErrorFile("Failed to check '{}': {}"_f << Description << fg_LastErrorStr());

		uint64 Size = uint64(FileSize.QuadPart);
		if (Size > _MaxSize)
			DMibErrorFile("'{}' is {} bytes, more than the {} allowed"_f << Description << Size << _MaxSize);

		if (Size > uint64(TCLimitsInt<umint>::mc_Max))
			DMibErrorFile("'{}' is {} bytes, more than fits in memory here"_f << Description << Size);

		CByteVector Data;
		Data.f_SetLen(umint(Size));
		umint nRead = 0;
		while (nRead < Data.f_GetLen())
		{
			DWORD nBytes = 0;
			if (!::ReadFile(File.m_pHandle, Data.f_GetArray() + nRead, DWORD(fg_Min(Data.f_GetLen() - nRead, gc_MaxIoSize)), &nBytes, nullptr))
				DMibErrorFile("Failed to read '{}': {}"_f << Description << fg_LastErrorStr());

			if (!nBytes)
				break;

			nRead += nBytes;
		}

		Data.f_SetLen(nRead);

		return Data;
	}

	void CFileBeneath::fs_WriteFile(CStr const &_Root, CStr const &_RelativePath, CByteVector const &_Data)
	{
		auto Components = fs_SplitRelativePath(_RelativePath);
		if (Components.f_IsEmpty())
			DMibErrorFile("'{}' names the root itself, not a file"_f << _RelativePath);

		CStr Description = _Root / _RelativePath;
		auto Directory = fg_OpenDirectory(_Root, Components, Components.f_GetLen() - 1, true);

		CHandle File;
		for (umint iAttempt = 0; !File.m_pHandle; ++iAttempt)
		{
			CWStr TempName = CStr(".FileBeneath.{}-{}.tmp"_f << GetCurrentProcessId() << g_iTemporaryFile.f_FetchAdd(1));
			NTSTATUS Status = fg_OpenAt(File, Directory.m_pHandle, TempName, GENERIC_WRITE | DELETE, FILE_NON_DIRECTORY_FILE, FILE_CREATE);
			if (Status < 0 && (Status != gc_Status_NameCollision || iAttempt + 1 >= gc_MaxTemporaryFileAttempts))
				DMibErrorFile("Failed to create a temporary file for '{}': {}"_f << Description << fg_StatusStr(Status));
		}

		// A write or rename that fails doesn't leave the temporary file behind.
		auto RemoveTemporary = g_OnScopeExit / [&]
			{
				fg_DeleteOpen(File.m_pHandle);
			}
		;

		umint nWritten = 0;
		while (nWritten < _Data.f_GetLen())
		{
			DWORD nBytes = 0;
			if (!::WriteFile(File.m_pHandle, _Data.f_GetArray() + nWritten, DWORD(fg_Min(_Data.f_GetLen() - nWritten, gc_MaxIoSize)), &nBytes, nullptr))
				DMibErrorFile("Failed to write '{}': {}"_f << Description << fg_LastErrorStr());

			nWritten += nBytes;
		}

		fg_RenameAt(File.m_pHandle, Directory.m_pHandle, Components.f_GetLast(), false, Description);
		RemoveTemporary.f_Clear();
	}

	void CFileBeneath::fs_CreateDirectory(CStr const &_Root, CStr const &_RelativePath)
	{
		auto Components = fs_SplitRelativePath(_RelativePath);
		fg_OpenDirectory(_Root, Components, Components.f_GetLen(), true);
	}

	TCVector<CFileBeneathEntry> CFileBeneath::fs_ListDirectory(CStr const &_Root, CStr const &_RelativePath)
	{
		auto Components = fs_SplitRelativePath(_RelativePath);
		auto Directory = fg_OpenDirectory(_Root, Components, Components.f_GetLen(), false, FILE_LIST_DIRECTORY);

		TCVector<CFileBeneathEntry> Entries;
		fg_List
			(
				Directory.m_pHandle
				, _Root / _RelativePath
				, [&](CWStr const &_Name, EFileBeneathType _Type)
				{
					Entries.f_Insert(CFileBeneathEntry{.m_Name = _Name, .m_Type = _Type});
				}
			)
		;

		return Entries;
	}

	bool CFileBeneath::fs_Rename(CStr const &_Root, CStr const &_From, CStr const &_To, bool _bNoReplace)
	{
		auto FromComponents = fs_SplitRelativePath(_From);
		auto ToComponents = fs_SplitRelativePath(_To);
		if (FromComponents.f_IsEmpty() || ToComponents.f_IsEmpty())
			DMibErrorFile("A rename needs a file or directory, not the root");

		CStr Description = "{} -> {}"_f << (_Root / _From) << (_Root / _To);
		auto FromDirectory = fg_OpenDirectory(_Root, FromComponents, FromComponents.f_GetLen() - 1, false);
		auto ToDirectory = fg_OpenDirectory(_Root, ToComponents, ToComponents.f_GetLen() - 1, true);

		CHandle From;
		NTSTATUS Status = fg_OpenAt(From, FromDirectory.m_pHandle, FromComponents.f_GetLast(), DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN_REPARSE_POINT);
		if (Status < 0)
			DMibErrorFile("Failed to rename '{}': {}"_f << Description << fg_StatusStr(Status));

		return fg_RenameAt(From.m_pHandle, ToDirectory.m_pHandle, ToComponents.f_GetLast(), _bNoReplace, Description);
	}

	void CFileBeneath::fs_Delete(CStr const &_Root, CStr const &_RelativePath)
	{
		auto Components = fs_SplitRelativePath(_RelativePath);
		if (Components.f_IsEmpty())
			DMibErrorFile("Refusing to delete the root");

		auto Directory = fg_OpenDirectory(_Root, Components, Components.f_GetLen() - 1, false);

		CHandle Entry;
		NTSTATUS Status = fg_OpenAt(Entry, Directory.m_pHandle, Components.f_GetLast(), DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN_REPARSE_POINT);
		if (fg_IsMissing(Status) || Status == gc_Status_DeletePending)
			return;

		if (Status < 0)
			DMibErrorFile("Failed to delete '{}': {}"_f << (_Root / _RelativePath) << fg_StatusStr(Status));

		if (!fg_DeleteOpen(Entry.m_pHandle))
			DMibErrorFile("Failed to delete '{}': {}"_f << (_Root / _RelativePath) << fg_LastErrorStr());
	}

	void CFileBeneath::fs_DeleteRecursive(CStr const &_Root, CStr const &_RelativePath, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort)
	{
		auto Components = fs_SplitRelativePath(_RelativePath);
		if (Components.f_IsEmpty())
			DMibErrorFile("Refusing to delete the root");

		CHandle Directory;
		try
		{
			Directory = fg_OpenDirectory(_Root, Components, Components.f_GetLen() - 1, false);
		}
		catch (NException::CException const &)
		{
			if (fs_GetType(_Root, CStr::fs_Join(TCVector<CStr>(Components.f_GetArray(), Components.f_GetLen() - 1), "/")) == EFileBeneathType::mc_None)
				return;

			throw;
		}

		fg_DeleteRecursiveAt(Directory.m_pHandle, Components.f_GetLast(), _Root / _RelativePath, _fCheckAbort);
	}

	/// The same as on POSIX, except that nothing changes in a program that has Unix permissions turned off. The new owner of a link can change
	/// where it points, so only pass links to change them on purpose.
	void CFileBeneath::fs_SetOwnerAndGroup(CStr const &_Root, CStr const &_RelativePath, CStr const &_Owner, CStr const &_Group)
	{
		using NMib::NPlatform::EUnixPermissionsClass;

		if (_Owner.f_IsEmpty() && _Group.f_IsEmpty())
			return;

		auto Components = fsp_SplitComponents(_RelativePath);

		CHandle File;
		CStr Path = _Root;
		while (Path.f_GetLen() > 1 && Path.f_EndsWith("/"))
			Path = Path.f_Left(Path.f_GetLen() - 1);

		if (Components.f_IsEmpty())
			File = fg_OpenRoot(_Root, FILE_READ_ATTRIBUTES);
		else
		{
			Path = Path / CStr::fs_Join(Components, "/");
			auto Directory = fg_OpenDirectory(_Root, Components, Components.f_GetLen() - 1, false);
			NTSTATUS Status = fg_OpenAt(File, Directory.m_pHandle, Components.f_GetLast(), FILE_READ_ATTRIBUTES, FILE_OPEN_REPARSE_POINT);
			if (Status < 0)
				DMibErrorFile("Failed to change ownership of '{}' ({})"_f << Path << fg_StatusStr(Status));
		}

		fg_SetAccount(File.m_pHandle, Path, EUnixPermissionsClass::mc_User, _Owner);
		fg_SetAccount(File.m_pHandle, Path, EUnixPermissionsClass::mc_Group, _Group);
	}
}
#endif
