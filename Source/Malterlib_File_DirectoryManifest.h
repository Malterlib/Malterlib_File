// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/DistributedActor>
#include <Mib/Cryptography/Hashes/SHA>
#include <Mib/Storage/Optional>

namespace NMib::NFile
{
	enum EDirectoryManifestSyncFlag /// \brief Flag for how to sync specific files
	{
		EDirectoryManifestSyncFlag_None             = 0          ///< Normal syncing. In this case the rsync is used for syncing changes
		, EDirectoryManifestSyncFlag_Append         = DMibBit(0) ///< Append syncing. Any changes are assumed to be append only
		, EDirectoryManifestSyncFlag_TransactionLog = DMibBit(1) ///< Should be used together with ESyncFlag_Append. This tells the backup manager to sync
		                                                         ///   writes to disk as quickly as possible.
	};

	struct CDirectoryManifestFile
	{
		bool operator == (CDirectoryManifestFile const &_Right) const noexcept;

		NStr::CStr const &f_GetFileName() const;
		bool f_IsDirectory() const;
		bool f_IsFile() const;
		bool f_IsLink() const;

		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream, uint32 _Version);

		template <typename tf_CJson>
		static EDirectoryManifestSyncFlag fs_ParseSyncFlags(tf_CJson const &_Json);

		static NEncoding::CEJsonSorted fs_GenerateSyncFlags(EDirectoryManifestSyncFlag _Flags);

		NStorage::TCOptional<NCryptography::CHashDigest_SHA256> m_Digest;
		uint64 m_Length = 0;
		NTime::CTime m_WriteTime;
		NStr::CStr m_OriginalPath;
		NStr::CStr m_SymlinkData;
		NStr::CStr m_Owner;
		NStr::CStr m_Group;
		NFile::EFileAttrib m_Attributes = NFile::EFileAttrib_None;
		EDirectoryManifestSyncFlag m_Flags = EDirectoryManifestSyncFlag_None;
	};

	enum class EDirectoryManifestConfigFlag : uint32
	{
		mc_None            = 0
		, mc_DisableDigest = DMibBit(0)
		, mc_FailOnError   = DMibBit(1) // Require an existing root directory and fail on search or entry errors. Windows still tolerates failure to read an existing entry's owner or group.
	};

	struct CDirectoryManifestConfig
	{
		using CDestination = NStorage::TCOptional<NStr::CStr>;

		enum EManifestConfigStreamVersion
		{
			EManifestConfigStreamVersion_Min                            = 0x101
			, EManifestConfigStreamVersion_SupportFlagsAndMaxDigestSize = 0x102
			, EManifestConfigStreamVersion_Current                      = 0x102
		};

		static NStr::CStr fs_ParseWildcard(NStr::CStr const &_Wildcard, bool &o_bRecursive);
		CDirectoryManifestConfig const &f_Validate() const;
		void f_AppendConfig(CDirectoryManifestConfig const &_Config);

		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream, uint32 _Version);

		NStr::CStr m_Root;                                                                    ///< The root directory of the backup.
		NContainer::TCMap<NStr::CStr, CDestination> m_IncludeWildcards = {{"^*", {}}};        ///< \brief Relative to m_Root. This is a file search. Only file name can have wildcards.
		                                                                                      ///   Use ^ in the beginning of the file path to create a recursive search. Value is used
		                                                                                      ///   for specifying the destination of the files in the manifest.
		                                                                                      ///   e.g. {"Folder1/^*", "Folder2"} will place all files from Folder1 in Folder2.
		NContainer::TCSet<NStr::CStr> m_ExcludeWildcards;                                     ///< Relative to m_Root. Evaluated after include wild cards as a filtering step on the
		                                                                                      ///   destination path. In remapped space.
		NContainer::TCMap<NStr::CStr, EDirectoryManifestSyncFlag> m_AddSyncFlagsWildcards;    ///< Relative to m_Root. In remapped space.
		NContainer::TCMap<NStr::CStr, EDirectoryManifestSyncFlag> m_RemoveSyncFlagsWildcards; ///< Relative to m_Root. Evaluated after m_AddSyncFlagsWildcards. In remapped space.
		uint64 m_MaxDigestSize = TCLimitsInt<uint64>::mc_Max;                                 ///< Maximum file size to calculate digests for.
		EDirectoryManifestConfigFlag m_Flags = EDirectoryManifestConfigFlag::mc_None;         ///< Flag options.
	};

	struct CDirectoryManifest
	{
		enum EManifestStreamVersion : uint32
		{
			EManifestStreamVersion_Min              = 0x102
			, EManifestStreamVersion_OptionalDigest = 0x103
			, EManifestStreamVersion_Current        = 0x103
		};

		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream, uint32 _Version);

		NEncoding::CEJsonSorted f_ToJson() const;
		static CDirectoryManifest fs_FromJson(NEncoding::CEJsonSorted const &_Json);

		static EDirectoryManifestSyncFlag fs_GetSyncFlags(CDirectoryManifestConfig const &_Config, NStr::CStr const &_FileName);

		static void fs_UpdateManifestFile
			(
				CDirectoryManifestConfig const &_Config
				, NStr::CStr const &_FileName
				, CDirectoryManifestFile &o_ManifestFile
				, NStr::CStr const &_OriginalPath
				, NFile::CFile::CFileChecksumState_SHA256 *o_pState = nullptr
				, NFile::EFileOpen _FileOpenFlags = NFile::EFileOpen_None
				, CDirectoryManifestFile const *_pPreviousManifestFile = nullptr
			)
		;
		static auto fs_GetManifest
			(
				CDirectoryManifestConfig const &_Config
				, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort
				, NContainer::TCMap<NStr::CStr, NFile::CFile::CFileChecksumState_SHA256> *o_pAppendStates = nullptr
				, NFile::EFileOpen _FileOpenFlags = NFile::EFileOpen_None
				, CDirectoryManifest const *_pPreviousManifest = nullptr
			)
			-> CDirectoryManifest
		;

		NContainer::TCMap<NStr::CStr, CDirectoryManifestFile> m_Files;
	};

	struct CDirectoryManifestLatestVersion : CDirectoryManifest
	{
		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream);
	};
}

#ifndef DMibPNoShortCuts
using namespace NMib::NFile;
#endif

#include "Malterlib_File_DirectoryManifest.hpp"
