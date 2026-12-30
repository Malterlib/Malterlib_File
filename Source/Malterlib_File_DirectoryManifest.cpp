// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Encoding/EJson>

#include "Malterlib_File_DirectoryManifest.h"

namespace NMib::NFile
{
	using namespace NFile;
	using namespace NContainer;
	using namespace NStr;

	NEncoding::CEJsonSorted CDirectoryManifestFile::fs_GenerateSyncFlags(EDirectoryManifestSyncFlag _Flags)
	{
		NEncoding::CEJsonSorted Json;
		Json.f_Array();

		if (_Flags & EDirectoryManifestSyncFlag_Append)
			Json.f_Insert("Append");
		if (_Flags & EDirectoryManifestSyncFlag_TransactionLog)
			Json.f_Insert("TransactionLog");

		return Json;
	}

	bool CDirectoryManifestFile::operator == (CDirectoryManifestFile const &_Right) const noexcept
	{
		return NStorage::fg_TupleReferences(m_Digest, m_Length, m_WriteTime, m_SymlinkData, m_Attributes, m_Owner, m_Group, m_Flags)
			== NStorage::fg_TupleReferences(_Right.m_Digest, _Right.m_Length, _Right.m_WriteTime, _Right.m_SymlinkData, _Right.m_Attributes, _Right.m_Owner, _Right.m_Group, _Right.m_Flags)
		;
	}

	bool CDirectoryManifestFile::f_IsDirectory() const
	{
		return (m_Attributes & (NFile::EFileAttrib_Directory | NFile::EFileAttrib_Link)) == NFile::EFileAttrib_Directory;
	}

	bool CDirectoryManifestFile::f_IsFile() const
	{
		return (m_Attributes & (NFile::EFileAttrib_Directory | NFile::EFileAttrib_Link)) == NFile::EFileAttrib_None;
	}

	bool CDirectoryManifestFile::f_IsLink() const
	{
		return (m_Attributes & NFile::EFileAttrib_Link) != NFile::EFileAttrib_None;
	}

	NStr::CStr const &CDirectoryManifestFile::f_GetFileName() const
	{
		return NContainer::TCMap<NStr::CStr, CDirectoryManifestFile>::fs_GetKey(*this);
	}

	NEncoding::CEJsonSorted CDirectoryManifest::f_ToJson() const
	{
		NEncoding::CEJsonSorted Json;
		Json.f_Object();

		for (auto &File : m_Files)
		{
			auto &FileName = m_Files.fs_GetKey(File);
			auto &Entry = Json[FileName];

			if (File.m_Digest)
				Entry["Digest"] = NContainer::CByteVector{File.m_Digest->f_GetData(), File.m_Digest->mc_Size};
			Entry["Length"] = File.m_Length;
			Entry["WriteTime"] = File.m_WriteTime;
			Entry["SymlinkData"] = File.m_SymlinkData;
			Entry["Attributes"] = NFile::CFile::fs_AttribToJson(File.m_Attributes);
			Entry["Owner"] = File.m_Owner;
			Entry["Group"] = File.m_Group;
			Entry["Flags"] = CDirectoryManifestFile::fs_GenerateSyncFlags(File.m_Flags);
		}

		return Json;
	}

	CDirectoryManifest CDirectoryManifest::fs_FromJson(NEncoding::CEJsonSorted const &_Json)
	{
		CDirectoryManifest Manifest;

		for (auto &File : _Json.f_Object())
		{
			auto &OutFile = Manifest.m_Files[File.f_Name()];
			auto &ManifestJson = File.f_Value();

			if (auto *pDigest = ManifestJson.f_GetMember("Digest"))
			{
				auto Digest = pDigest->f_Binary();

				NCryptography::CHashDigest_SHA256 OutDigest;

				if (Digest.f_GetLen() != OutDigest.mc_Size)
					DMibError("Digest is wrong size");

				NMemory::fg_MemCopy(OutDigest.f_GetData(), Digest.f_GetArray(), OutDigest.mc_Size);

				OutFile.m_Digest = fg_Move(OutDigest);
			}
			OutFile.m_Length = ManifestJson["Length"].f_Integer();
			OutFile.m_WriteTime = ManifestJson["WriteTime"].f_Date();
			OutFile.m_SymlinkData = ManifestJson["SymlinkData"].f_String();
			OutFile.m_Attributes = NFile::CFile::fs_AttribFromJson(ManifestJson["Attributes"]);
			OutFile.m_Owner = ManifestJson["Owner"].f_String();
			OutFile.m_Group = ManifestJson["Group"].f_String();
			OutFile.m_Flags = CDirectoryManifestFile::fs_ParseSyncFlags(ManifestJson["Flags"]);
		}

		return Manifest;
	}

	EDirectoryManifestSyncFlag CDirectoryManifest::fs_GetSyncFlags(CDirectoryManifestConfig const &_Config, NStr::CStr const &_FileName)
	{
		EDirectoryManifestSyncFlag OutFlags = EDirectoryManifestSyncFlag_None;
		for (auto &Flags : _Config.m_AddSyncFlagsWildcards)
		{
			auto &Wildcard = _Config.m_AddSyncFlagsWildcards.fs_GetKey(Flags);
			if (fg_StrMatchWildcard(_FileName.f_GetStr(), Wildcard.f_GetStr()) == EMatchWildcardResult_WholeStringMatchedAndPatternExhausted)
				OutFlags |= Flags;
		}

		for (auto &Flags : _Config.m_RemoveSyncFlagsWildcards)
		{
			auto &Wildcard = _Config.m_RemoveSyncFlagsWildcards.fs_GetKey(Flags);
			if (fg_StrMatchWildcard(_FileName.f_GetStr(), Wildcard.f_GetStr()) == EMatchWildcardResult_WholeStringMatchedAndPatternExhausted)
				OutFlags &= ~Flags;
		}

		return OutFlags;
	}

	namespace
	{
		bool fg_IsUpToDate(CDirectoryManifestFile const &_PreviousManifestFile, CDirectoryManifestFile const &_ManifestFile, CStr const &_OriginalFileName)
		{
			if (_PreviousManifestFile.m_WriteTime != _ManifestFile.m_WriteTime)
				return false;

			if (_PreviousManifestFile.m_OriginalPath != _ManifestFile.m_OriginalPath)
				return false;

			if (_PreviousManifestFile.m_Length != CFile::fs_GetFileSize(_OriginalFileName))
				return false;

			return true;
		}
	}

	void CDirectoryManifest::fs_UpdateManifestFile
		(
			CDirectoryManifestConfig const &_Config
			, NStr::CStr const &_FileName
			, CDirectoryManifestFile &o_ManifestFile
			, NStr::CStr const &_OriginalPath
			, NFile::CFile::CFileChecksumState_SHA256 *o_pState
			, NFile::EFileOpen _FileOpenFlags
			, CDirectoryManifestFile const *_pPreviousManifestFile
		)
	{
		using namespace NFile;
		using namespace NStr;

		auto OriginalFileName = CFile::fs_AppendPath(_Config.m_Root, _OriginalPath);
		o_ManifestFile.m_OriginalPath = _OriginalPath;
		o_ManifestFile.m_Flags = fs_GetSyncFlags(_Config, _FileName);

		// Windows can allow listing without READ_CONTROL. Omitting the entry could cause deletion on the receiver.
		bool bUnreadable = false;
		auto fGetAccount = [&](CStr (*_fGet)(CStr const &_Path)) -> CStr
			{
				try
				{
					return _fGet(OriginalFileName);
				}
				catch (CExceptionFile const &)
				{
#ifdef DPlatformFamily_Windows
					if (!CFile::fs_FileExists(OriginalFileName, EFileAttrib_File | EFileAttrib_Directory | EFileAttrib_Link))
#endif
						throw;
				}

				bUnreadable = true;

				return {};
			}
		;

		if (o_ManifestFile.m_Attributes & EFileAttrib_Link)
		{
			o_ManifestFile.m_SymlinkData = CFile::fs_ResolveSymbolicLink(OriginalFileName);
			o_ManifestFile.m_Owner = fGetAccount(&CFile::fs_GetOwnerOnLink);
			o_ManifestFile.m_Group = fGetAccount(&CFile::fs_GetGroupOnLink);
			o_ManifestFile.m_Attributes = CFile::fs_GetAttributesOnLink(OriginalFileName);
			o_ManifestFile.m_WriteTime = CFile::fs_GetWriteTimeOnLink(OriginalFileName);
		}
		else
		{
			o_ManifestFile.m_WriteTime = CFile::fs_GetWriteTime(OriginalFileName);
			o_ManifestFile.m_Owner = fGetAccount(&CFile::fs_GetOwner);
			o_ManifestFile.m_Group = fGetAccount(&CFile::fs_GetGroup);

			if (!(o_ManifestFile.m_Attributes & EFileAttrib_Directory))
			{
				if (_pPreviousManifestFile && fg_IsUpToDate(*_pPreviousManifestFile, o_ManifestFile, OriginalFileName))
				{
					o_ManifestFile.m_Digest = _pPreviousManifestFile->m_Digest;
					o_ManifestFile.m_Length = _pPreviousManifestFile->m_Length;
				}
				else
				{
					NFile::CFile::CFileChecksumState_SHA256 TempState;
					auto pState = o_pState;
					if (_FileOpenFlags != NFile::EFileOpen_None)
					{
						if (!pState)
							pState = &TempState;
						pState->m_pFile->f_Open(OriginalFileName, _FileOpenFlags);
					}
					else
						DMibFastCheck(pState);

					{
						CFile *pFile = nullptr;
						CFile LocalFile;

						if (pState)
							pFile = &(*pState->m_pFile);
						else
							pFile = &LocalFile;

						auto &File = *pFile;

						if (!File.f_IsValid())
							File.f_Open(OriginalFileName, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);

						CMibFilePos Length;
						Length = File.f_GetLength();

						if (pState)
							pState->m_Length = Length;

						o_ManifestFile.m_Length = Length;
					}

					if (!fg_IsSet(_Config.m_Flags, EDirectoryManifestConfigFlag::mc_DisableDigest) && o_ManifestFile.m_Length <= _Config.m_MaxDigestSize)
					{
						o_ManifestFile.m_Digest = CFile::fs_GetFileChecksum_SHA256(OriginalFileName, pState);
						o_ManifestFile.m_Length = pState->m_Length;
					}
				}
			}

			// An inherited ACL could allow broader access than the unreadable source DACL.
			if (bUnreadable && (o_ManifestFile.m_Attributes & EFileAttrib_Directory) && !(o_ManifestFile.m_Attributes & EFileAttrib_AllUnixPermissions))
				o_ManifestFile.m_Attributes |= EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute;
		}
	}

	NStr::CStr CDirectoryManifestConfig::fs_ParseWildcard(NStr::CStr const &_Wildcard, bool &o_bRecursive)
	{
		auto WildcardFile = CFile::fs_GetFile(_Wildcard);
		o_bRecursive = false;
		if (WildcardFile.f_StartsWith("^"))
		{
			o_bRecursive = true;
			return CFile::fs_AppendPath(CFile::fs_GetPath(_Wildcard), WildcardFile.f_Extract(1));
		}
		else
			return _Wildcard;
	}

	namespace
	{
		void fg_ValidateWildcard(NStr::CStr const &_Wildcard, bool _bIsFileSearch)
		{
			if (CFile::fs_IsPathAbsolute(_Wildcard))
				DMibError("Wildcards cannot be absolute paths. They need to be relative to root.");

			if (_bIsFileSearch)
			{
				if (CFile::fs_GetPath(_Wildcard).f_FindChars("%*") >= 0)
					DMibError("Wildcards can only appear for file part of files searches. Directories cannot be wildcarded.");
			}

			if (CFile::fs_HasRelativeComponents(_Wildcard))
				DMibError("Wildcards cannot contain relative path components '..' or '.'");
		}

		template <typename tf_CContainer>
		void fg_ValidateWildcards(tf_CContainer const &_Container, bool _bIsFileSearch)
		{
			for (auto iWildcard = _Container.f_GetIterator(); iWildcard; ++iWildcard)
				fg_ValidateWildcard(iWildcard.f_GetKey(), _bIsFileSearch);
		}

		void fg_ValidateDestination(NStorage::TCOptional<NStr::CStr> const &_Destination)
		{
			if (!_Destination)
				return;

			CStr Error;
			if (!CFile::fs_IsSafeRelativePath(*_Destination, Error))
				DMibError("Destinations cannot {}."_f << Error);
		}

		template <typename tf_CContainer>
		void fg_ValidateDestinations(tf_CContainer const &_Container)
		{
			for (auto &Destination : _Container)
				fg_ValidateDestination(Destination);
		}
	}

	auto CDirectoryManifest::fs_GetManifest
		(
			CDirectoryManifestConfig const &_Config
			, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort
			, NContainer::TCMap<NStr::CStr, NFile::CFile::CFileChecksumState_SHA256> *o_pAppendStates
			, NFile::EFileOpen _FileOpenFlags
			, CDirectoryManifest const *_pPreviousManifest
		)
		-> CDirectoryManifest
	{
		CDirectoryManifest BackupManifest;

		// A search alone cannot distinguish a missing root from an empty directory.
		if (fg_IsSet(_Config.m_Flags, EDirectoryManifestConfigFlag::mc_FailOnError) && !CFile::fs_FileExists(_Config.m_Root, EFileAttrib_Directory))
			DMibErrorFile("The manifest root '{}' is not an existing directory"_f << _Config.m_Root);

		TCMap<CStr, CStr> DestinationMapping;
		TCMap<CStr, CStr> DestinationMappingReverse;

		for (auto &Destination : _Config.m_IncludeWildcards)
		{
			auto &Wildcard = _Config.m_IncludeWildcards.fs_GetKey(Destination);

			bool bRecursive = false;
			auto WildcardParsed = CDirectoryManifestConfig::fs_ParseWildcard(Wildcard, bRecursive);

			CFile::CFindFilesOptions Options{CFile::fs_AppendPath(_Config.m_Root, WildcardParsed), bRecursive};
			CStr FindPath = CFile::fs_GetPath(Options.m_Path);
			Options.m_AttribMask = EFileAttrib_File | EFileAttrib_Directory | EFileAttrib_Link;
			Options.m_fCheckAbort = _fCheckAbort;
			Options.m_bFailOnError = fg_IsSet(_Config.m_Flags, EDirectoryManifestConfigFlag::mc_FailOnError);

			for (auto &FoundFile : CFile::fs_FindFiles(Options))
			{
				CStr OriginalPath = CFile::fs_MakePathRelative(FoundFile.m_Path, _Config.m_Root);
				CStr RelativePath;
				if (Destination)
					RelativePath = CFile::fs_AppendPath(*Destination, CFile::fs_MakePathRelative(FoundFile.m_Path, FindPath));
				else
					RelativePath = OriginalPath;

				if (*DestinationMapping(RelativePath, FoundFile.m_Path) != FoundFile.m_Path)
					DMibError("Manifest config maps different files to the same destination");

				if (*DestinationMappingReverse(FoundFile.m_Path, RelativePath) != RelativePath)
					DMibError("Manifest config maps same file to different destinations");

				auto Mapping = BackupManifest.m_Files(RelativePath);
				if (!Mapping.f_WasCreated())
					continue;

				auto &ManifestFile = *Mapping;
				ManifestFile.m_Attributes = FoundFile.m_Attribs;
				ManifestFile.m_OriginalPath = OriginalPath;
			}
		}

		TCSet<CStr> ToRemove;
		TCMap<CStr, CDirectoryManifestConfig::CDestination> ImplicitDirectories;

		for (auto &ManifestFile : BackupManifest.m_Files)
		{
			auto &RelativePath = BackupManifest.m_Files.fs_GetKey(ManifestFile);
			if (fg_StrMatchesAnyWildcardInContainerKeys(RelativePath, _Config.m_ExcludeWildcards))
			{
				ToRemove[RelativePath];
				continue;
			}

			try
			{
				CFile::CFileChecksumState_SHA256 ChecksumState;

				CDirectoryManifestFile const *pPreviousManifestFile = nullptr;
				if (_pPreviousManifest && !(o_pAppendStates && (ManifestFile.m_Flags & EDirectoryManifestSyncFlag_Append)))
					pPreviousManifestFile = _pPreviousManifest->m_Files.f_FindEqual(RelativePath);

				fs_UpdateManifestFile(_Config, RelativePath, ManifestFile, ManifestFile.m_OriginalPath, &ChecksumState, _FileOpenFlags, pPreviousManifestFile);

				if (o_pAppendStates && (ManifestFile.m_Flags & EDirectoryManifestSyncFlag_Append))
					(*o_pAppendStates)[RelativePath] = fg_Move(ChecksumState);
			}
			catch (NFile::CExceptionFile const &)
			{
				if (fg_IsSet(_Config.m_Flags, EDirectoryManifestConfigFlag::mc_FailOnError))
					throw;

				// TODO: Report this error somewhere
				ToRemove[RelativePath];
			}

			CStr Directory = CFile::fs_GetPath(RelativePath);
			while (!Directory.f_IsEmpty())
			{
				if (RelativePath != ManifestFile.m_OriginalPath)
				{
					if (ManifestFile.f_IsDirectory())
						ImplicitDirectories(Directory, ManifestFile.m_OriginalPath);
					else
						ImplicitDirectories(Directory, CFile::fs_GetPath(ManifestFile.m_OriginalPath));
				}
				else
					ImplicitDirectories[Directory] = CDirectoryManifestConfig::CDestination{};
				Directory = CFile::fs_GetPath(Directory);
			}
		}

		for (auto &File : ToRemove)
			BackupManifest.m_Files.f_Remove(File);

		for (auto &Destination : ImplicitDirectories)
		{
			auto &File = ImplicitDirectories.fs_GetKey(Destination);

			CStr OriginalPath;
			if (Destination)
				OriginalPath = *Destination;
			else
				OriginalPath = File;

			auto Attributes = CFile::fs_GetAttributes(CFile::fs_AppendPath(_Config.m_Root, OriginalPath));
			if (!(Attributes & EFileAttrib_Directory))
				continue; // Should be a directory

			auto Mapping = BackupManifest.m_Files(File);
			if (!Mapping.f_WasCreated())
				continue;

			auto &ManifestFile = *Mapping;

			ManifestFile.m_Attributes = Attributes;
			fs_UpdateManifestFile(_Config, File, ManifestFile, OriginalPath);
		}

		return BackupManifest;
	}

	CDirectoryManifestConfig const &CDirectoryManifestConfig::f_Validate() const
	{
		if (!NFile::CFile::fs_IsPathAbsolute(m_Root))
			DMibError("Root path is not absolute");

		fg_ValidateWildcards(m_IncludeWildcards, true);
		fg_ValidateDestinations(m_IncludeWildcards);
		fg_ValidateWildcards(m_ExcludeWildcards, false);
		fg_ValidateWildcards(m_AddSyncFlagsWildcards, false);
		fg_ValidateWildcards(m_RemoveSyncFlagsWildcards, false);

		return *this;
	}
}
