// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NFile
{
	struct ICFileSystemInterface
	{
		struct CCopyFilesProgress
		{
			//! Reports data copied.
			/*! Return false to abort. */
			virtual bool f_IncreaseProgress(uint64 _nInc) = 0;
			virtual void f_StepDown(uint64 _nMax) = 0;
			virtual void f_StepUp() = 0;
		};

		enum ECopyFilesBackupFlag
		{
			ECopyFilesBackupFlag_None                = 0
			, ECopyFilesBackupFlag_Incremental       = DMibBit(0)
			, ECopyFilesBackupFlag_MarkDestBackedUp  = DMibBit(1)
			, ECopyFilesBackupFlag_ClearDestBackedUp = DMibBit(2)
		};

		virtual ~ICFileSystemInterface();
		// Minimal interface
		virtual NStorage::TCSharedPointer<NStream::CBinaryStreamDefaultRef> f_OpenStream(NStr::CStr const &_FileName, NMib::NFile::EFileOpen _OpenFlags) const = 0;
		virtual void f_DeleteFile(NStr::CStr const &_File) const = 0;
		virtual void f_DeleteDirectory(NStr::CStr const &_File) const = 0;
		virtual void f_RenameFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo) const = 0;
		virtual void f_CreateDirectory(NStr::CStr const &_Path) const = 0;
		virtual auto f_FindFiles
			(
				NStr::CStr const &_FindPath
				, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File
				, bool _bRecursive = false
				, bool _bFollowLinks = true
			)
			const
			-> NContainer::TCVector<NStr::CStr> = 0
		;
		virtual bool f_FileExists(NStr::CStr const &_File, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File) const = 0;

		virtual EFileAttrib f_GetAttributes(NStr::CStr const &_File) const = 0;
		virtual void f_SetAttributes(NStr::CStr const &_File, EFileAttrib _Attribs) const = 0;

		virtual void f_SetCreationTime(NStr::CStr const &_File, NTime::CTime const &_Time) = 0;
		virtual void f_SetAccessTime(NStr::CStr const &_File, NTime::CTime const &_Time) = 0;
		virtual void f_SetWriteTime(NStr::CStr const &_File, NTime::CTime const &_Time) = 0;
		virtual NTime::CTime f_GetCreationTime(NStr::CStr const &_File) const = 0;
		virtual NTime::CTime f_GetAccessTime(NStr::CStr const &_File) const = 0;
		virtual NTime::CTime f_GetWriteTime(NStr::CStr const &_File) const = 0;

		// Optional interface

		virtual void f_CreateSymbolicLink(NMib::NStr::CStr const &_FileFrom, NMib::NStr::CStr const &_FileTo, NMib::NFile::EFileAttrib _Type, NMib::NFile::ESymbolicLinkFlag _Flags) const;
		virtual void f_CreateHardLink(NMib::NStr::CStr const &_FileFrom, NMib::NStr::CStr const &_FileTo) const;
		virtual NMib::NStr::CStr f_ResolveSymbolicLink(NMib::NStr::CStr const &_FileFrom) const;
		virtual EFileAttrib f_GetAttributesOnLink(NStr::CStr const &_File) const;
		virtual void f_DeleteLink(NStr::CStr const &_LocalPath) const;
		virtual bool f_CanCreateSymbolicLink(NMib::NFile::EFileAttrib _Type, NMib::NFile::ESymbolicLinkFlag _Flags) const;

		virtual bool f_MakeFileWritable(NStr::CStr const &_LocalPath, bool _bWritable = true) const;
		virtual bool f_IsFileWritable(NStr::CStr const &_LocalPath) const;
		virtual auto f_FindFilesNoRoot
			(
				NStr::CStr const &_FindPath
				, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File
				, bool _bRecursive = false
				, bool _bFollowLinks = true
			)
			const
			-> NContainer::TCVector<NStr::CStr>
		;
		virtual bool f_IsValid() const;

		virtual void f_DeleteDirectoryRecursive(NStr::CStr const &_File, bool _bRemoveWriteProtection = false) const;
		virtual void f_CopyFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo, CFileProgress &_Progress) const;
		virtual void f_CopyFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo) const;
		virtual void f_CopyFileRaw(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo) const;
		virtual void f_CopyFileRaw(NStr::CStr const &_FileFrom, ICFileSystemInterface &_ToFS, NStr::CStr const &_FileTo) const;
		virtual void f_WriteFile(NContainer::CByteVector const &_FileFrom, NStr::CStr const &_FileTo) const;
		virtual NContainer::CByteVector f_ReadFile(NStr::CStr const &_FileFrom) const;
		virtual void f_CopyFiles
			(
				NStr::CStr const &_FindPath
				, NStr::CStr const &_ToPath
				, bool _bRecursive = true
				, bool _bRaw = false
				, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File
			)
			const
		;
		virtual bool f_FileIsSame(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName) const;
		virtual auto f_CopyFileDiff
			(
				NContainer::CByteVector const &_SourceData
				, NStr::CStr const &_ToFileName
				, NTime::CTime const &_FileTime
				, EFileAttrib _AddAttribs = EFileAttrib_None
			)
			const
			-> bool
		;
		virtual bool f_CopyFileDiff(NStr::CStr const &_FromFileName, NStr::CStr const &_ToFileName, bool _bCopyDate) const;
		virtual void f_RenameFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo, CFileProgress &_Progress) const;
		virtual NMib::NStream::CFilePos f_GetFreeSpace(NMib::NStr::CStr const &_Path) const;
		virtual NMib::NStream::CFilePos f_GetUsedSpace(NMib::NStr::CStr const &_Path) const;
		virtual CMibFilePos f_GetFileSize(NStr::CStr const &_Path) const;
		virtual NCryptography::CHashDigest_MD5 f_GetFileChecksum(NStr::CStr const &_Path) const;
		virtual void f_WriteStringToFile(NStr::CStr const &_Path, NStr::CStr const &_ToWrite, bool _bAddBOM = true) const;
		virtual NStr::CStr f_ReadStringFromFile(NStr::CStr const &_Path, bool _bAssumeUTF8 = false) const;
		void f_CopyFiles
			(
				NStr::CStr const &_FindPath
				, ICFileSystemInterface &_ToFS
				, NStr::CStr const &_ToPath
				, bool _bRecursive = true
				, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File
			)
			const
		;
		void f_CopyFilesWithAttribs
			(
				NStr::CStr const &_FindPath
				, ICFileSystemInterface &_ToFS
				, NStr::CStr const &_ToPath
				, bool _bRecursive = true
				, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File
			)
			const
		;

		//! Copy files recursively.
		/*! Returns true if completed successfully. */
		virtual auto f_CopyFiles_Backup
			(
				NStr::CStr const &_Path
				, ICFileSystemInterface &_ToFS
				, ECopyFilesBackupFlag _Flags
				, NFunction::TCFunction<bool (NStr::CStr const &_Filename)> const &_fShouldBackup
				, CCopyFilesProgress *_pProgress = nullptr
				, NContainer::TCMap<NStr::CStr, NTime::CTime> *_pSourceCleared = nullptr
			)
			-> bool
		;

	private:
		void fp_DeleteFilesInDirs(NStr::CStr const &_File, bool _bRemoveWriteProtection, NStr::CStr &_Errors) const;
	};

	struct CFileSystemInterface_Disk : public ICFileSystemInterface
	{
		NStorage::TCSharedPointer<NStream::CBinaryStreamDefaultRef> f_OpenStream(NStr::CStr const &_FileName, NMib::NFile::EFileOpen _OpenFlags) const override;
		EFileAttrib f_GetAttributes(NStr::CStr const &_File) const override;
		void f_SetAttributes(NStr::CStr const &_File, EFileAttrib _Attribs) const override;
		void f_DeleteFile(NStr::CStr const &_File) const override;
		void f_DeleteDirectory(NStr::CStr const &_File) const override;
		void f_RenameFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo) const override;
		void f_CreateDirectory(NStr::CStr const &_Path) const override;
		auto f_FindFiles(NStr::CStr const &_FindPath, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File, bool _bRecursive = false, bool _bFollowLinks = true) const
			-> NContainer::TCVector<NStr::CStr> override
		;

		void f_SetCreationTime(NStr::CStr const &_File, NTime::CTime const &_Time) override;
		void f_SetAccessTime(NStr::CStr const &_File, NTime::CTime const &_Time) override;
		void f_SetWriteTime(NStr::CStr const &_File, NTime::CTime const &_Time) override;
		NTime::CTime f_GetCreationTime(NStr::CStr const &_File) const override;
		NTime::CTime f_GetAccessTime(NStr::CStr const &_File) const override;
		NTime::CTime f_GetWriteTime(NStr::CStr const &_File) const override;

		void f_CreateSymbolicLink(NMib::NStr::CStr const &_FileFrom, NMib::NStr::CStr const &_FileTo, NMib::NFile::EFileAttrib _Type, NMib::NFile::ESymbolicLinkFlag _Flags) const override;
		void f_CreateHardLink(NMib::NStr::CStr const &_FileFrom, NMib::NStr::CStr const &_FileTo) const override;
		NMib::NStr::CStr f_ResolveSymbolicLink(NMib::NStr::CStr const &_FileFrom) const override;
		EFileAttrib f_GetAttributesOnLink(NStr::CStr const &_File) const override;
		void f_DeleteLink(NStr::CStr const &_LocalPath) const override;
		bool f_CanCreateSymbolicLink(NMib::NFile::EFileAttrib _Type, NMib::NFile::ESymbolicLinkFlag _Flags) const override;

		bool f_FileExists(NStr::CStr const &_File, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File) const override;
		bool f_MakeFileWritable(NStr::CStr const &_LocalPath, bool _bWritable) const override;
		bool f_IsFileWritable(NStr::CStr const &_LocalPath) const override;
		void f_DeleteDirectoryRecursive(NStr::CStr const &_File, bool _bRemoveWriteProtection = false) const override;
		void f_CopyFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo, CFileProgress &_Progress) const override;
		void f_CopyFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo) const override;
		void f_CopyFileRaw(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo) const override;
		void f_CopyFileRaw(NStr::CStr const &_FileFrom, ICFileSystemInterface &_ToFS, NStr::CStr const &_FileTo) const override;
		void f_WriteFile(NContainer::CByteVector const &_FileFrom, NStr::CStr const &_FileTo) const override;
		NContainer::CByteVector f_ReadFile(NStr::CStr const &_FileFrom) const override;
		void f_CopyFiles
			(
				NStr::CStr const &_FindPath
				, NStr::CStr const &_ToPath
				, bool _bRecursive = true
				, bool _bRaw = false
				, NFile::EFileAttrib _AttribMask = EFileAttrib_Directory | EFileAttrib_File
			)
			const override
		;
		auto f_CopyFileDiff(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName, NTime::CTime const &_FileTime, EFileAttrib _AddAttribs = EFileAttrib_None) const
			-> bool override
		;
		bool f_FileIsSame(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName) const override;
		bool f_CopyFileDiff(NStr::CStr const &_FromFileName, NStr::CStr const &_ToFileName, bool _bCopyDate) const override;
		void f_RenameFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo, CFileProgress &_Progress) const override;
		NMib::NStream::CFilePos f_GetFreeSpace(NMib::NStr::CStr const &_Path) const override;
		NMib::NStream::CFilePos f_GetUsedSpace(NMib::NStr::CStr const &_Path) const override;
		CMibFilePos f_GetFileSize(NStr::CStr const &_Path) const override;
		NCryptography::CHashDigest_MD5 f_GetFileChecksum(NStr::CStr const &_Path) const override;
		void f_WriteStringToFile(NStr::CStr const &_Path, NStr::CStr const &_ToWrite, bool _bAddBOM) const override;
		NStr::CStr f_ReadStringFromFile(NStr::CStr const &_Path, bool _bAssumeUTF8 = false) const override;
	};
}

#ifndef DMibPNoShortCuts
using namespace NMib::NFile;
#endif
