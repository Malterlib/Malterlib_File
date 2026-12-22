// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/OnScopeExitCatch>
#include <Mib/Cryptography/RandomID>
#include <Mib/Encoding/EJson>
#ifdef DPlatformFamily_Windows
#	include <Mib/Core/PlatformSpecific/WindowsError>
#	include <Mib/Core/PlatformSpecific/WindowsFilePath>
#	include <Mib/Core/PlatformSpecific/WindowsUnixPermissions>
#endif

#ifndef DPlatformFamily_Windows
#	include <limits.h>
#	include <sys/stat.h>
#	include <unistd.h>
#endif

namespace NMib::NFile
{
	DMibImpErrorClassImplement(CExceptionFileLocked);

	struct CSubSystem_File : public CSubSystem
	{
		struct CThreadLocal
		{
			CThreadLocal() = default;

			CThreadLocal(CThreadLocal const &_ThreadLocal);

			NAtomic::TCAtomic<bool> m_bEnableAttributesEmulation = true;
		};

		NThread::TCThreadLocal<CThreadLocal, NMemory::CAllocator_Heap, NThread::EThreadLocalFlag_Inherit> m_ThreadLocal;
	};

	CSubSystem_File::CThreadLocal::CThreadLocal(CThreadLocal const &_ThreadLocal)
		: m_bEnableAttributesEmulation(_ThreadLocal.m_bEnableAttributesEmulation.f_Load())
	{
	}

	constinit TCSubSystem<CSubSystem_File, ESubSystemDestruction_BeforeMemoryManager> g_MalterlibSubSystem_File = {DAggregateInit};

	CFile::CSetAttributeEmulationScope::CSetAttributeEmulationScope(bool _bEnableEmulation)
		: mp_bEnableEmulation(_bEnableEmulation)
	{
		auto &ThreadLocal = *g_MalterlibSubSystem_File->m_ThreadLocal;

		mp_bPreviousEnableEmulation = ThreadLocal.m_bEnableAttributesEmulation;
		ThreadLocal.m_bEnableAttributesEmulation = _bEnableEmulation;
	}

	CFile::CSetAttributeEmulationScope::~CSetAttributeEmulationScope()
	{
	}

	void CFile::CSetAttributeEmulationScope::f_Suspend() noexcept
	{
		auto &ThreadLocal = *g_MalterlibSubSystem_File->m_ThreadLocal;
		ThreadLocal.m_bEnableAttributesEmulation = mp_bPreviousEnableEmulation;
	}

	void CFile::CSetAttributeEmulationScope::f_ResumeNoExcept() noexcept
	{
		auto &ThreadLocal = *g_MalterlibSubSystem_File->m_ThreadLocal;
		mp_bPreviousEnableEmulation = ThreadLocal.m_bEnableAttributesEmulation;
		ThreadLocal.m_bEnableAttributesEmulation = mp_bEnableEmulation;
	}

	bool CFile::CSetAttributeEmulationScope::fs_IsEmulationEnabled()
	{
		auto &ThreadLocal = *g_MalterlibSubSystem_File->m_ThreadLocal;
		return ThreadLocal.m_bEnableAttributesEmulation;
	}

	namespace
	{
		void fg_FindFilesLeaf
			(
				NStr::CStr const &_FindPath
				, NFunction::TCFunctionNoAlloc<bool (NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse)> const &_fFoundFile
				, bool _bCatchExceptions
				, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort
			)
		{
			auto fDoFind = [&]
				{
					void *pFind = nullptr;
					pFind = NSys::NFile::fg_FindOpen(_FindPath);
					auto Cleanup = g_OnScopeExit / [&]
						{
							NSys::NFile::fg_FindClose(pFind);
						}
					;

					EFileAttrib Attribs;
					NStr::CStr const *pPath = NSys::NFile::fg_FindNext(pFind, Attribs);
					while (pPath)
					{
						if ((Attribs & EFileAttrib_Directory) && !(Attribs & EFileAttrib_Link))
						{
							_fFoundFile(*pPath, Attribs, true);
							_fFoundFile(*pPath, Attribs, false);
						}
						else
							_fFoundFile(*pPath, Attribs, false);
						if (_fCheckAbort)
							_fCheckAbort();
						pPath = NSys::NFile::fg_FindNext(pFind, Attribs);
					}
				}
			;
			if (_bCatchExceptions)
			{
				try
				{
					fDoFind();
				}
				catch (NFile::CExceptionFile const &)
				{
				}
			}
			else
				fDoFind();
		}

		void fg_FindFilesRecurse
			(
				NStr::CStr const &_Path
				, NStr::CStr const &_Pattern
				, NFunction::TCFunctionNoAlloc<bool (NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse)> const &_fFoundFile
				, bool _bCatchExceptions
				, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort
			)
		{
			auto fDoFind = [&]()
				{
					{
						NStr::CStr ToFind = _Path + "*";
						void *pFind = nullptr;
						pFind = NSys::NFile::fg_FindOpen(ToFind);
						auto Cleanup = g_OnScopeExit / [&]
							{
								NSys::NFile::fg_FindClose(pFind);
							}
						;
						EFileAttrib Attribs;
						NStr::CStr const *pPath = NSys::NFile::fg_FindNext(pFind, Attribs);

						while (pPath)
						{
							if ((Attribs & EFileAttrib_Directory) && !(Attribs & EFileAttrib_Link))
							{
								if (_fFoundFile(*pPath, Attribs, true))
								{
									fg_FindFilesRecurse(*pPath + "/", _Pattern, _fFoundFile, _bCatchExceptions, _fCheckAbort);
									_fFoundFile(*pPath, Attribs, false);
								}
							}
							else if (NStr::fg_StrMatchWildcard(CFile::fs_GetFile(*pPath).f_GetStr(), _Pattern.f_GetStr()) == NStr::EMatchWildcardResult_WholeStringMatchedAndPatternExhausted)
								_fFoundFile(*pPath, Attribs, false);
							if (_fCheckAbort)
								_fCheckAbort();
							pPath = NSys::NFile::fg_FindNext(pFind, Attribs);
						}
					}
				}
			;

			if (_bCatchExceptions)
			{
				try
				{
					fDoFind();
				}
				catch (NFile::CExceptionFile const &)
				{
				}
			}
			else
				fDoFind();
		}

		void fg_FindFiles
			(
				NStr::CStr const &_FindPath
				, NFunction::TCFunctionNoAlloc<bool (NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse)> const &_fFoundFile
				, bool _bCatchExceptions
				, bool _bRecursive
				, NFunction::TCFunctionNoAlloc<void ()> const &_fCheckAbort = {}
			)
		{
			if (_bRecursive)
			{
				NStr::CStr Whole = _FindPath;
				NStr::CStr BasePath = CFile::fs_GetPath(Whole) + "/";
				NStr::CStr Pattern = Whole.f_Extract(BasePath.f_GetLen());

				fg_FindFilesRecurse(BasePath, Pattern, _fFoundFile, _bCatchExceptions, _fCheckAbort);
			}
			else
				fg_FindFilesLeaf(_FindPath, _fFoundFile, _bCatchExceptions, _fCheckAbort);
		}
	}

	void CFile::fs_CopyFiles(NStr::CStr const &_FindPath, NStr::CStr const &_ToPath, bool _bRecursive, bool _bRaw, EFileAttrib _AttribMask)
	{
		NContainer::TCVector<NStr::CStr> Paths;
		if (_AttribMask & EFileAttrib_Directory)
			Paths = fs_FindFiles(_FindPath, EFileAttrib_Directory, _bRecursive);

		NContainer::TCVector<NStr::CStr> Files;
		if (_AttribMask & EFileAttrib_File)
			Files = fs_FindFiles(_FindPath, EFileAttrib_File, _bRecursive);

		umint nPaths = Paths.f_GetLen();

		NStr::CStr RootPath = fs_GetPath(_FindPath) + "/";
		umint RootPathLen = RootPath.f_GetLen();
		NStr::CStr ToPath = _ToPath + "/";

		for (umint iPath = 0; iPath < nPaths; ++iPath)
		{
			NStr::CStr Path = Paths[iPath].f_Extract(RootPathLen);
			fs_CreateDirectory(ToPath + Path);
		}

		umint nFiles = Files.f_GetLen();
		for (umint iFile = 0; iFile < nFiles; ++iFile)
		{
			NStr::CStr Path = Files[iFile].f_Extract(RootPathLen);
			NStr::CStr ToFile = ToPath + Path;
			fs_CreateDirectory(fs_GetPath(ToFile));

			if (_bRaw)
				fs_CopyFileRaw(Files[iFile], ToFile);
			else
				fs_CopyFile(Files[iFile], ToFile);
		}
	}

	NStr::CStr CFile::fs_ReadStringFromVector(NContainer::CByteVector const &_File, bool _bAssumeUTF8)
	{
		NStr::CStr FileData;
		NStream::TCBinaryStreamMemoryPtr<> Stream;
		Stream.f_OpenRead(_File.f_GetArray(), _File.f_GetLen());
		FileData = NStr::CStr::fs_ReadTextStream(Stream, _bAssumeUTF8);
		return FileData;
	}

	uint8 *CFile::fp_GetCacheBuffer()
	{
		if (mp_bNonTracked)
			return mp_CacheBufferNonTracked.f_GetArray();
		else
			return mp_CacheBuffer.f_GetArray();
	}

	umint CFile::fp_GetCacheBufferLen()
	{
		if (mp_bNonTracked)
			return mp_CacheBufferNonTracked.f_GetLen();
		else
			return mp_CacheBuffer.f_GetLen();
	}

	void CFile::fp_FlushCache()
	{
		if (!(mp_OpenFlags & EFileOpen_NoLocalCache) && mp_bCacheDirty)
		{
			CMibFilePos CacheSize = fg_Min(CMibFilePos(fp_GetCacheBufferLen()), mp_CachedFileLen - mp_CachePos);
			if (CacheSize > 0)
			{
				CMibFilePos nBytes = NSys::NFile::fg_Write(mp_pFile, fp_GetCacheBuffer(), mp_CachePos, CacheSize);
				if (nBytes != CacheSize)
					DMibErrorFile("Not all bytes were written");
			}

			mp_bCacheDirty = false;
		}
	}

	void *CFile::fp_GetCache(CMibFilePos _CurrentPos, umint &_nBytesAvailable)
	{
		CMibFilePos CacheSize = fp_GetCacheBufferLen();
		if (mp_CachePos >= 0 && _CurrentPos >= mp_CachePos && _CurrentPos < mp_CachePos + CacheSize)
		{
			umint Offset = (_CurrentPos - mp_CachePos);
			_nBytesAvailable = CacheSize - Offset;
			return fp_GetCacheBuffer() + (_CurrentPos - mp_CachePos);
		}

		if (mp_bCacheDirty)
			fp_FlushCache();

		mp_CachePos = fg_AlignDown(_CurrentPos, CacheSize);

		CMibFilePos CacheReadSize = fg_Min(CMibFilePos(CacheSize), mp_CachedFileLen - mp_CachePos);
		if (CacheReadSize > 0)
		{
			CMibFilePos nBytes = NSys::NFile::fg_Read(mp_pFile, fp_GetCacheBuffer(), mp_CachePos, CacheReadSize);
			if (nBytes != CacheReadSize)
				DMibErrorFile("Not all bytes were read");
		}

		umint Offset = (_CurrentPos - mp_CachePos);
		_nBytesAvailable = CacheSize - Offset;
		return fp_GetCacheBuffer() + (_CurrentPos - mp_CachePos);
	}

	CMibFilePos CFile::fp_GetLength() const
	{
		if (mp_OpenFlags & EFileOpen_NoLocalCache)
			return NSys::NFile::fg_GetSize(mp_pFile);
		else
			return mp_CachedFileLen;
	}

	void *CFile::f_GetOSFile() const
	{
		fp_CheckOpen();
		return NSys::NFile::fg_GetOSFile(mp_pFile);
	}

	void CFile::f_ReadNoLocalCache(CMibFilePos _Position, void *_pDest, umint _nBytes)
	{
		fp_CheckOpen();

		if (!(mp_OpenFlags & EFileOpen_Read))
			DMibErrorFile("Cannot perform read, file not opened for read");

		umint nBytes = NSys::NFile::fg_Read(mp_pFile, _pDest, _Position, _nBytes);

		if (nBytes != _nBytes)
			DMibErrorFile("Not all bytes were read");
	}

	void CFile::f_Read(void *_pDest, umint _nBytes)
	{
		fp_CheckOpen();

		if (!(mp_OpenFlags & EFileOpen_Read))
			DMibErrorFile("Cannot perform read, file not opened for read");

		if (!(mp_OpenFlags & EFileOpen_NoFileLength))
		{
			if ((mp_FilePos + (CMibFilePos)_nBytes) > fp_GetLength())
				DMibErrorFile("Read call would have read past end of file");
		}

		if (mp_OpenFlags & EFileOpen_NoLocalCache)
		{
			umint nBytes = NSys::NFile::fg_Read(mp_pFile, _pDest, mp_FilePos, _nBytes);

			if (nBytes != _nBytes)
				DMibErrorFile("Not all bytes were read");

			mp_FilePos += nBytes;
		}
		else
		{
			umint ToCopy = _nBytes;
			CMibFilePos CurrentPos = mp_FilePos;
			uint8 *pDest = (uint8 *)_pDest;
			while (ToCopy)
			{
				umint nBytesAvailable;
				void *pCache = fp_GetCache(CurrentPos, nBytesAvailable);
				umint nThisTime = fg_Min(nBytesAvailable, ToCopy);
				NMemory::fg_MemCopy(pDest, pCache, nThisTime);
				ToCopy -= nThisTime;
				CurrentPos += nThisTime;
				pDest += nThisTime;
			}

			mp_FilePos += _nBytes;
		}
	}

	void CFile::f_WriteNoLocalCache(CMibFilePos _Position, void const *_pSrc, umint _nBytes)
	{
		fp_CheckOpen();

		if (!(mp_OpenFlags & EFileOpen_Write))
			DMibErrorFile("Cannot perform write, file not opened for write");

		umint nBytes = NSys::NFile::fg_Write(mp_pFile, _pSrc, _Position, _nBytes);

		if (nBytes != _nBytes)
			DMibErrorFile("Not all bytes were written");
	}

	void CFile::f_Write(void const *_pSrc, umint _nBytes)
	{
		fp_CheckOpen();

		if (!(mp_OpenFlags & EFileOpen_Write))
			DMibErrorFile("Cannot perform write, file not opened for write");

		if (mp_OpenFlags & EFileOpen_NoLocalCache)
		{
			umint nBytes = NSys::NFile::fg_Write(mp_pFile, _pSrc, mp_FilePos, _nBytes);

			if (nBytes != _nBytes)
				DMibErrorFile("Not all bytes were written");

			mp_FilePos += nBytes;
		}
		else
		{
			umint ToCopy = _nBytes;
			uint8 const *pSrc = (uint8 *)_pSrc;
			while (ToCopy)
			{
				umint nBytesAvailable;
				void *pCache = fp_GetCache(mp_FilePos, nBytesAvailable);
				umint nThisTime = fg_Min(nBytesAvailable, ToCopy);
				NMemory::fg_MemCopy(pCache, pSrc, nThisTime);
				mp_bCacheDirty = true;
				mp_FilePos += nThisTime;
				mp_CachedFileLen = fg_Max(mp_CachedFileLen, mp_FilePos);
				ToCopy -= nThisTime;
				pSrc += nThisTime;
			}
		}
	}

	CFile::CFile()
	{
	}

	CFile::CFile(CFile &&_Other)
		: mp_pFile(_Other.mp_pFile)
		, mp_FilePos(_Other.mp_FilePos)
		, mp_OpenFlags(_Other.mp_OpenFlags)
		, mp_CachePos(_Other.mp_CachePos)
		, mp_bCacheDirty(_Other.mp_bCacheDirty)
		, mp_bNonTracked(_Other.mp_bNonTracked)
		, mp_CachedFileLen(_Other.mp_CachedFileLen)
		, mp_CacheBuffer(fg_Move(_Other.mp_CacheBuffer))
		, mp_CacheBufferNonTracked(fg_Move(_Other.mp_CacheBufferNonTracked))
	{
		_Other.mp_pFile = nullptr;
	}

	CFile &CFile::operator = (CFile &&_Other)
	{
		mp_pFile = _Other.mp_pFile;
		mp_FilePos = _Other.mp_FilePos;
		mp_OpenFlags = _Other.mp_OpenFlags;
		mp_CachePos = _Other.mp_CachePos;
		mp_bCacheDirty = _Other.mp_bCacheDirty;
		mp_bNonTracked = _Other.mp_bNonTracked;
		mp_CachedFileLen = _Other.mp_CachedFileLen;
		mp_CacheBuffer = fg_Move(_Other.mp_CacheBuffer);
		mp_CacheBufferNonTracked = fg_Move(_Other.mp_CacheBufferNonTracked);
		_Other.mp_pFile = nullptr;
		return *this;
	}

	CFile::CFile(NStr::CStr const &_FileName, NMib::NFile::EFileOpen _OpenFlags)
	{
		mp_pFile = nullptr;
		f_Open(_FileName, _OpenFlags);
	}

	CFile::CFile(NStr::CStrNonTracked const &_FileName, NMib::NFile::EFileOpen _OpenFlags)
	{
		mp_pFile = nullptr;
		f_Open(_FileName, _OpenFlags);
	}

	// The destructor suppresses flush and close errors. Call f_Close() to receive them.
	CFile::~CFile()
	{
		f_Close(false);
	}

	bool CFile::f_IsValid() const
	{
		return mp_pFile != 0;
	}

	void CFile::f_Close(bool _bCanThrow)
	{
		// A failed flush leaves the cache dirty. Reset it on every exit so f_SetCacheSize cannot write through a closed file.
		auto ResetCache = g_OnScopeExit / [&]
			{
				mp_bCacheDirty = false;
				mp_CacheBuffer.f_Clear();
				mp_CacheBufferNonTracked.f_Clear();
			}
		;

		if (mp_pFile)
		{
			// Even a failed close can release the descriptor for reuse.
			auto fClose = [&]
				{
					NSys::NFile::fg_Close(fg_Exchange(mp_pFile, nullptr));
				}
			;
			try
			{
				try
				{
					fp_FlushCache();
				}
				catch (CExceptionFile const &)
				{
					mp_bCacheDirty = false;
					try
					{
						fClose();
					}
					catch (CExceptionFile const &)
					{
						// Preserve the flush error if close also fails.
					}
					throw;
				}
				fClose();
			}
			catch (CExceptionFile const &)
			{
				if (_bCanThrow)
					throw;
			}
		}
	}

	void CFile::f_Open(void *_pFile, ESysFileTag _Tag, EFileOpen _OpenFlags)
	{
		f_Close();
		mp_FilePos = 0;
		mp_OpenFlags = _OpenFlags;
		mp_bCacheDirty = false;
		mp_bNonTracked = false;
		mp_CachePos = -1;
		mp_pFile = _pFile;
		if (!(mp_OpenFlags & EFileOpen_NoLocalCache))
		{
			mp_CachedFileLen = NSys::NFile::fg_GetSize(mp_pFile);
			mp_CacheBuffer.f_SetLen(mcp_DefaultCacheSize);
		}
		else
			mp_CachedFileLen = -1;
	}

	void CFile::f_Open(NStr::CStr const &_FileName, NMib::NFile::EFileOpen _OpenFlags, EFileAttrib _Attributes)
	{
		NMib::NFile::EFileOpen OpenFlags = _OpenFlags;
		if (OpenFlags & EFileOpen_Directory || (OpenFlags & (EFileOpen_Read | EFileOpen_Write)) == EFileOpen_None)
			OpenFlags |= EFileOpen_NoLocalCache;
		if (!(OpenFlags & EFileOpen_NoLocalCache))
			OpenFlags |= EFileOpen_Read;

		f_Close();
		mp_FilePos = 0;
		mp_OpenFlags = _OpenFlags;
		mp_bCacheDirty = false;
		mp_bNonTracked = false;
		mp_CachePos = -1;
		mp_pFile = NSys::NFile::fg_Open(_FileName, OpenFlags, _Attributes);
		if (!(mp_OpenFlags & EFileOpen_NoLocalCache))
		{
			mp_CachedFileLen = NSys::NFile::fg_GetSize(mp_pFile);
			mp_CacheBuffer.f_SetLen(mcp_DefaultCacheSize);
		}
		else
			mp_CachedFileLen = -1;
	}

	void CFile::f_Open(NStr::CStrNonTracked const &_FileName, NMib::NFile::EFileOpen _OpenFlags, EFileAttrib _Attributes)
	{
		NMib::NFile::EFileOpen OpenFlags = _OpenFlags;
		if ((_OpenFlags & EFileOpen_Directory) || !(_OpenFlags & (EFileOpen_Read | EFileOpen_Write)))
			OpenFlags |= EFileOpen_NoLocalCache;

		if (!(OpenFlags & EFileOpen_NoLocalCache))
			OpenFlags |= EFileOpen_Read;

		f_Close();
		mp_FilePos = 0;
		mp_OpenFlags = _OpenFlags;
		mp_bCacheDirty = false;
		mp_bNonTracked = true;
		mp_CachePos = -1;
		mp_pFile = NSys::NFile::fg_Open(_FileName, OpenFlags, _Attributes);
		if (!(mp_OpenFlags & EFileOpen_NoLocalCache))
		{
			mp_CachedFileLen = NSys::NFile::fg_GetSize(mp_pFile);
			mp_CacheBufferNonTracked.f_SetLen(mcp_DefaultCacheSize);
		}
		else
			mp_CachedFileLen = -1;
	}

	void CFile::f_FileEnumOtherHandles(NContainer::TCVector<NMib::NFile::CFileHandle> &_HandleInfo)
	{
		fp_CheckOpen();
		NSys::NFile::fg_FileEnumOtherHandles(mp_pFile, _HandleInfo);
	}

	void CFile::fs_FileEnumOtherHandles(NStr::CStr const &_FileName, NContainer::TCVector<NMib::NFile::CFileHandle> &_HandleInfo)
	{
		NSys::NFile::fg_FileEnumOtherHandles(_FileName, _HandleInfo);
	}

	void CFile::f_FlushCache()
	{
		fp_CheckOpen();
		fp_FlushCache();
	}

	void CFile::f_SetCacheSize(umint _CacheSize)
	{
		DMibRequire(_CacheSize > 0);
		DMibAnalyzerAssume(_CacheSize > 0);
		fp_FlushCache();
		if (!(mp_OpenFlags & EFileOpen_NoLocalCache))
		{
			umint NewCacheSize = umint(1) << fg_GetHighestBitSetNoZero(_CacheSize);
			mp_CachePos = -1;
			if (mp_bNonTracked)
				mp_CacheBufferNonTracked.f_SetLen(NewCacheSize);
			else
				mp_CacheBuffer.f_SetLen(NewCacheSize);
		}
	}

	void CFile::f_Flush(bool _bLocalCacheOnly)
	{
		fp_CheckOpen();
		fp_FlushCache();
		if (!_bLocalCacheOnly && (mp_OpenFlags & EFileOpen_Write))
			NSys::NFile::fg_Flush(mp_pFile);
	}

	bool CFile::f_IsAtEndOfFile() const
	{
		fp_CheckOpen();
		return mp_FilePos >= fp_GetLength();
	}

	void CFile::f_SetLength(CMibFilePos const &_Length)
	{
		fp_CheckOpen();
		fp_FlushCache();

		NSys::NFile::fg_SetSize(mp_pFile, _Length);

		if (!(mp_OpenFlags & EFileOpen_NoLocalCache))
			mp_CachedFileLen = _Length;
	}

	CMibFilePos CFile::f_GetLength() const
	{
		fp_CheckOpen();
		return fp_GetLength();
	}

	void CFile::f_SetCreationTime(NTime::CTime const &_Time)
	{
		fp_CheckOpen();
		NSys::NFile::fg_SetCreationTime(mp_pFile, _Time);
	}

	void CFile::f_SetAccessTime(NTime::CTime const &_Time)
	{
		fp_CheckOpen();
		NSys::NFile::fg_SetAccessTime(mp_pFile, _Time);
	}

	void CFile::f_SetWriteTime(NTime::CTime const &_Time)
	{
		fp_CheckOpen();
		NSys::NFile::fg_SetWriteTime(mp_pFile, _Time);
	}

	NTime::CTime CFile::f_GetCreationTime()
	{
		fp_CheckOpen();
		return NSys::NFile::fg_GetCreationTime(mp_pFile);
	}

	NTime::CTime CFile::f_GetAccessTime()
	{
		fp_CheckOpen();
		return NSys::NFile::fg_GetAccessTime(mp_pFile);
	}

	NTime::CTime CFile::f_GetWriteTime()
	{
		fp_CheckOpen();
		return NSys::NFile::fg_GetWriteTime(mp_pFile);
	}

	EFileAttrib CFile::f_GetAttributes()
	{
		fp_CheckOpen();
		return NSys::NFile::fg_GetAttributes(mp_pFile);
	}

	CUniqueFileIdentifier CFile::f_GetUniqueIdentifier() const
	{
		fp_CheckOpen();
		return NSys::NFile::fg_GetUniqueIdentifier(mp_pFile);
	}

	void CFile::f_SetAttributes(EFileAttrib _Attribs)
	{
		fp_CheckOpen();
		return NSys::NFile::fg_SetAttributes(mp_pFile, _Attribs);
	}

	void CFile::fs_SetAttributes(NStr::CStr const &_FileName, EFileAttrib _Attribs)
	{
		return NSys::NFile::fg_SetAttributes(_FileName, _Attribs);
	}

	EFileAttrib CFile::fs_GetAttributes(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetAttributes(_FileName);
	}

	void CFile::fs_SetAttributesOnLink(NStr::CStr const &_FileName, EFileAttrib _Attribs)
	{
		return NSys::NFile::fg_SetAttributesOnLink(_FileName, _Attribs);
	}

	EFileAttrib CFile::fs_GetAttributesOnLink(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetAttributesOnLink(_FileName);
	}

	CUniqueFileIdentifier CFile::fs_GetUniqueIdentifier(NMib::NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetUniqueIdentifier(_FileName);
	}

	CUniqueFileIdentifier CFile::fs_GetUniqueIdentifierOnLink(NMib::NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetUniqueIdentifierOnLink(_FileName);
	}

	NTime::CTime CFile::fs_GetCreationTime(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetCreationTime(_FileName);
	}

	NTime::CTime CFile::fs_GetAccessTime(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetAccessTime(_FileName);
	}

	NTime::CTime CFile::fs_GetWriteTime(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetWriteTime(_FileName);
	}

	NTime::CTime CFile::fs_GetCreationTimeOnLink(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetCreationTimeOnLink(_FileName);
	}

	NTime::CTime CFile::fs_GetAccessTimeOnLink(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetAccessTimeOnLink(_FileName);
	}

	NTime::CTime CFile::fs_GetWriteTimeOnLink(NStr::CStr const &_FileName)
	{
		return NSys::NFile::fg_GetWriteTimeOnLink(_FileName);
	}

	void CFile::fs_SetCreationTime(NStr::CStr const &_FileName, NTime::CTime const &_Time)
	{
		return NSys::NFile::fg_SetCreationTime(_FileName, _Time);
	}

	void CFile::fs_SetAccessTime(NStr::CStr const &_FileName, NTime::CTime const &_Time)
	{
		return NSys::NFile::fg_SetAccessTime(_FileName, _Time);
	}

	void CFile::fs_SetWriteTime(NStr::CStr const &_FileName, NTime::CTime const &_Time)
	{
		return NSys::NFile::fg_SetWriteTime(_FileName, _Time);
	}

	void CFile::fs_SetCreationTimeOnLink(NStr::CStr const &_FileName, NTime::CTime const &_Time)
	{
		return NSys::NFile::fg_SetCreationTimeOnLink(_FileName, _Time);
	}

	void CFile::fs_SetAccessTimeOnLink(NStr::CStr const &_FileName, NTime::CTime const &_Time)
	{
		return NSys::NFile::fg_SetAccessTimeOnLink(_FileName, _Time);
	}

	void CFile::fs_SetWriteTimeOnLink(NStr::CStr const &_FileName, NTime::CTime const &_Time)
	{
		return NSys::NFile::fg_SetWriteTimeOnLink(_FileName, _Time);
	}

	EFileAttrib CFile::fs_GetSupportedAttributes()
	{
		return NSys::NFile::fg_GetSupportedAttributes();
	}

	EFileAttrib CFile::fs_GetValidAttributes()
	{
		return NSys::NFile::fg_GetValidAttributes();
	}

	void CFile::f_SetOwner(NStr::CStr const &_Owner)
	{
		fp_CheckOpen();
		NSys::NFile::fg_SetOwner(mp_pFile, _Owner);
	}

	void CFile::f_SetGroup(NStr::CStr const &_Group)
	{
		fp_CheckOpen();
		NSys::NFile::fg_SetGroup(mp_pFile, _Group);
	}

	void CFile::f_SetPosition(NStream::CFilePos _Pos)
	{
		fp_CheckOpen();
		if (_Pos < 0)
			DMibErrorFile("Position is negative");

		if (!(mp_OpenFlags & EFileOpen_Write) && _Pos > fp_GetLength())
			DMibErrorFile("Position is past end of file");

		mp_FilePos = _Pos;
	}

	void CFile::f_SetPositionFromEnd(NStream::CFilePos _Pos)
	{
		fp_CheckOpen();
		if (!(mp_OpenFlags & EFileOpen_Write) && _Pos > 0)
			DMibErrorFile("Position is past end of file");

		NStream::CFilePos FileSize = fp_GetLength();
		FileSize += _Pos;
		if (FileSize < 0)
			DMibErrorFile("Position is negative");

		mp_FilePos = FileSize;
	}

	void CFile::f_AddPosition(NStream::CFilePos _Pos)
	{
		fp_CheckOpen();
		NStream::CFilePos NewPos = mp_FilePos + _Pos;
		if (NewPos < 0)
			DMibErrorFile("New position would negative");

		if (!(mp_OpenFlags & EFileOpen_Write) && NewPos > fp_GetLength())
			DMibErrorFile("New position would past end of file");

		mp_FilePos = NewPos;
	}

	bool CFile::f_IsValidReadPosition(NStream::CFilePos _Pos) const
	{
		fp_CheckOpen();
		return _Pos >= 0 && _Pos < fp_GetLength();
	}

	void CFile::f_LockRange(CMibFilePos const &_Offset, CMibFilePos const &_NumBytes, EFileLock _Flags)
	{
		fp_CheckOpen();
		NSys::NFile::fg_LockRange(mp_pFile, _Offset, _NumBytes, _Flags);
	}

	void CFile::f_UnlockRange(CMibFilePos const &_Offset, CMibFilePos const &_NumBytes)
	{
		fp_CheckOpen();
		NSys::NFile::fg_UnlockRange(mp_pFile, _Offset, _NumBytes);
	}

	NStream::CFilePos CFile::f_GetPosition() const
	{
		fp_CheckOpen();
		return mp_FilePos;
	}

	bool CFile::fs_MakeFileWritable(NStr::CStr const &_LocalPath, bool _bWritable)
	{
		try
		{
			EFileAttrib SupportedAttributes = CFile::fs_GetSupportedAttributes();
			EFileAttrib ValidAttributes = CFile::fs_GetValidAttributes();
			EFileAttrib Attributes = CFile::fs_GetAttributes(_LocalPath);
			if (_bWritable)
			{
#ifdef DPlatformFamily_Windows
				// Supplying the mode again could replace a custom ACL.
				if (Attributes & EFileAttrib_UserWrite)
					ValidAttributes = EFileAttrib_None;
#endif
				if (!fs_IsFileWritable(Attributes))
					CFile::fs_SetAttributes(_LocalPath, (Attributes & ~EFileAttrib_ReadOnly) | (SupportedAttributes & EFileAttrib_UserWrite) | ValidAttributes);
			}
			else
			{
				if (!(Attributes & NMib::NFile::EFileAttrib_ReadOnly))
					CFile::fs_SetAttributes(_LocalPath, Attributes | NMib::NFile::EFileAttrib_ReadOnly);
			}
		}
		catch (CExceptionFile const &)
		{
			return false;
		}
		return true;
	}

	bool CFile::fs_IsFileWritable(NStr::CStr const &_LocalPath)
	{
		try
		{
			return fs_IsFileWritable(CFile::fs_GetAttributes(_LocalPath));
		}
		catch (CExceptionFile)
		{
			return false;
		}
	}

	// Read-only takes precedence. Require owner write permission on platforms that report it.
	bool CFile::fs_IsFileWritable(EFileAttrib _Attributes)
	{
		if (_Attributes & EFileAttrib_ReadOnly)
			return false;

		return (_Attributes & EFileAttrib_UserWrite) || !(CFile::fs_GetSupportedAttributes() & EFileAttrib_UserWrite);
	}

	// Pass attributes that preserve EFileAttrib_Link. fs_MakeFileWritable follows symbolic links and can change a target outside the tree. On
	// Windows, that is the case for the Unix permissions of the target.
	bool CFile::fs_MakeFileWritableFollowsLink(EFileAttrib _Attributes)
	{
		return (_Attributes & EFileAttrib_Link) != EFileAttrib_None;
	}

	// Clear the Windows read-only attribute or macOS immutable flag of the symbolic link itself so it cannot block replacement.
	void CFile::fs_MakeLinkWritable(NStr::CStr const &_LocalPath)
	{
#if defined(DPlatformFamily_Windows) || defined(DPlatformFamily_macOS)
		EFileAttrib Attributes = fs_GetAttributesOnLink(_LocalPath);
		if (!(Attributes & EFileAttrib_ReadOnly))
			return;

		Attributes &= ~EFileAttrib_ReadOnly;
#	ifdef DPlatformFamily_macOS
		Attributes |= EFileAttrib_UnixAttributesValid;
#	endif
		fs_SetAttributesOnLink(_LocalPath, Attributes);
#endif
	}

	namespace
	{
		// Hard links share permissions. Try deleting the entry first because unlinking a file on POSIX does not require
		// write permission on the file. A Windows read-only attribute or a macOS immutable flag can still block deletion.
		void fg_DeleteFileRetryingUnprotected(NStr::CStr const &_File)
		{
#if defined(DPlatformFamily_Windows) || defined(DPlatformFamily_macOS)
			EFileAttrib Attributes = EFileAttrib_None;
			try
			{
				CFile::fs_DeleteFile(_File);
				return;
			}
			catch (CExceptionFile const &)
			{
				Attributes = CFile::fs_GetAttributesOnLink(_File);
				if (!(Attributes & EFileAttrib_ReadOnly))
					throw;
			}

			// If the retry fails, try to restore the saved protection, which is shared by all hard links to the file.
			auto RestoreProtection = g_OnScopeExitCatch / [&]
				{
#	ifdef DPlatformFamily_Windows
					if (Attributes & EFileAttrib_Link)
						CFile::fs_SetAttributesOnLink(_File, Attributes);
					else
						CFile::fs_SetAttributes(_File, Attributes);
#	else
					CFile::fs_SetAttributesOnLink(_File, Attributes | EFileAttrib_UnixAttributesValid);
#	endif
				}
			;

#	ifdef DPlatformFamily_Windows
			if (Attributes & EFileAttrib_Link)
				CFile::fs_SetAttributesOnLink(_File, Attributes & ~EFileAttrib_ReadOnly);
			else
				CFile::fs_SetAttributes(_File, Attributes & ~EFileAttrib_ReadOnly);
#	else
			// Pass the original mode bits so clearing UF_IMMUTABLE preserves permissions.
			CFile::fs_SetAttributesOnLink(_File, (Attributes & ~EFileAttrib_ReadOnly) | EFileAttrib_UnixAttributesValid);
#	endif

			CFile::fs_DeleteFile(_File);
			RestoreProtection.f_Clear();
#else
			CFile::fs_DeleteFile(_File);
#endif
		}

		void fg_DeleteTreeEntry(NStr::CStr const &_Path, EFileAttrib _Attributes, bool _bRemoveWriteProtection)
		{
			if (_bRemoveWriteProtection && CFile::fs_MakeFileWritableFollowsLink(_Attributes))
			{
				CFile::fs_DeleteLink(_Path);
				return;
			}

			if (_bRemoveWriteProtection && (_Attributes & EFileAttrib_ReadOnly))
				CFile::fs_MakeFileWritable(_Path);

			CFile::fs_DeleteFile(_Path);
		}
	}

	// Delete the link without following it. On macOS, if deletion fails and the link has UF_IMMUTABLE set,
	// clear that flag and retry. If the retry fails, try to restore the flag.
	void CFile::fs_DeleteLink(NStr::CStr const &_LocalPath)
	{
		fg_DeleteFileRetryingUnprotected(_LocalPath);
	}

	void fg_DeleteFilesInDirs(NStr::CStr const &_File, bool _bRemoveWriteProtection, NStr::CStr &_Errors)
	{
		NContainer::TCVector<CFile::CFoundFile> Files;
		auto Attribs = CFile::fs_GetAttributes(_File);
		try
		{
			if (!((Attribs & EFileAttrib_Directory) && !(Attribs & EFileAttrib_Link)))
			{
				if (_bRemoveWriteProtection)
					fg_DeleteFileRetryingUnprotected(_File);
				else
					CFile::fs_DeleteFile(_File);
				return;
			}
		}
		catch (CExceptionFile const &_Exception)
		{
			NStr::fg_AddStrSep(_Errors, _Exception.f_GetErrorStr(), DMibNewLine);
			return;
		}

		Files = CFile::fs_FindFilesEx(CFile::fs_AppendPath(_File, "*"), EFileAttrib_File | EFileAttrib_Directory, false);
		// First recurse down
		for (auto iFile = Files.f_GetIterator(); iFile; ++iFile)
		{
			if ((iFile->m_Attribs & NFile::EFileAttrib_File) || (iFile->m_Attribs & NFile::EFileAttrib_Link))
			{
				try
				{
					fg_DeleteTreeEntry(iFile->m_Path, iFile->m_Attribs, _bRemoveWriteProtection);
				}
				catch (CExceptionFile const &_Exception)
				{
					NStr::fg_AddStrSep(_Errors, _Exception.f_GetErrorStr(), DMibNewLine);
				}
			}
			else if (iFile->m_Attribs & EFileAttrib_Directory)
				fg_DeleteFilesInDirs(iFile->m_Path, _bRemoveWriteProtection, _Errors);
		}
		try
		{
			if ((Attribs & EFileAttrib_Directory) && !(Attribs & EFileAttrib_Link))
				CFile::fs_DeleteDirectory(_File);
		}
		catch (CExceptionFile const &_Exception)
		{
			NStr::fg_AddStrSep(_Errors, _Exception.f_GetErrorStr(), DMibNewLine);
		}
	}

	void CFile::fs_DeleteDirectoryRecursive(NStr::CStr const &_File, bool _bRemoveWriteProtection)
	{
		NStr::CStr Errors;
		fg_DeleteFilesInDirs(_File, _bRemoveWriteProtection, Errors);

		if (!Errors.f_IsEmpty())
			DMibErrorFile(Errors);
	}

	void CFile::fs_CopyFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo, CFileProgress &_Progress)
	{
		NSys::NFile::fg_Copy(_FileFrom, _FileTo, _Progress);
	}

	void CFile::fs_CopyFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		NSys::NFile::fg_Copy(_FileFrom, _FileTo);
	}

	void CFile::fs_DuplicateFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		NSys::NFile::fg_Duplicate(_FileFrom, _FileTo);
	}

	bool CFile::fs_TryDuplicateFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		return NSys::NFile::fg_TryDuplicate(_FileFrom, _FileTo);
	}

	// Clones data blocks with fresh-file metadata. Returns false if cloning is unsupported.
	bool CFile::fs_TryCloneFileData(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		return NSys::NFile::fg_TryCloneData(_FileFrom, _FileTo);
	}

	void CFile::fs_CopyFileRaw(CFile &_FileFrom, CFile &_FileTo)
	{
		NStream::CFilePos Len = _FileFrom.f_GetLength() - _FileFrom.f_GetPosition();
		CFileIoTempBuffer Buffer;

		while (Len)
		{
			auto BufferResult = Buffer.f_UseBuffer(Len);
			_FileFrom.f_Read(BufferResult.m_pBuffer, BufferResult.m_nBytes);
			_FileTo.f_Write(BufferResult.m_pBuffer, BufferResult.m_nBytes);
			Len -= BufferResult.m_nBytes;
		}
	}

	void CFile::fs_CopyFileRaw(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		CFile InFile;
		CFile OutFile;
		InFile.f_Open(_FileFrom, EFileOpen_Read | EFileOpen_ShareAll);
		OutFile.f_Open(_FileTo, EFileOpen_Write | EFileOpen_ShareAll);
		fs_CopyFileRaw(InFile, OutFile);
		OutFile.f_Close();
	}

	void CFile::fs_CreateSymbolicLink(NMib::NStr::CStr const &_FileFrom, NMib::NStr::CStr const &_FileTo, EFileAttrib _Type, ESymbolicLinkFlag _Flags)
	{
		return NSys::NFile::fg_CreateSymbolicLink(_FileFrom, _FileTo, _Type, _Flags);
	}

	void CFile::fs_CreateHardLink(NMib::NStr::CStr const &_FileFrom, NMib::NStr::CStr const &_FileTo)
	{
		return NSys::NFile::fg_CreateHardLink(_FileFrom, _FileTo);
	}

	NMib::NStr::CStr CFile::fs_ResolveSymbolicLink(NMib::NStr::CStr const &_FileFrom)
	{
		return NSys::NFile::fg_ResolveSymbolicLink(_FileFrom);
	}

	// Compare _Path and its ancestors with _Directory by file identity. On a match, o_Relative is the part of _Path below it, or empty if
	// _Path itself matches. The search includes drive and UNC share roots.
	bool CFile::fs_FindAncestorByIdentity(NStr::CStr const &_Path, NStr::CStr const &_Directory, NStr::CStr &o_Relative)
	{
		using namespace NStr;

		CStr Directory = fs_GetExpandedPath(_Directory);
		if (!fs_FileExists(Directory, EFileAttrib_Directory))
			return false;

		auto Identifier = fs_GetUniqueIdentifier(Directory);
		CStr Path = fs_GetExpandedPath(_Path);
		CStr Drive = fs_GetDrive(Path);
		CStr Relative;
		for (CStr Ancestor = Path; !Ancestor.f_IsEmpty();)
		{
			if (fs_FileExists(Ancestor, EFileAttrib_Directory) && fs_GetUniqueIdentifier(Ancestor) == Identifier)
			{
				o_Relative = Relative;
				return true;
			}

			// For a UNC path, fs_GetDrive returns the server. The share is the last directory to check.
			CStr Parent = fs_GetPath(Ancestor);
			if (Parent.f_IsEmpty() || Parent == Ancestor || (Parent == Drive && !Drive.f_EndsWith(":")))
				break;

			Relative = fs_GetFile(Ancestor) / Relative;
			Ancestor = Parent;
		}

		return false;
	}

#ifndef DPlatformFamily_Windows
	// Resolve an absolute directory path. A .. after a symbolic link walks up from the link target.
	// On success, o_Resolved contains no links, . or .. components. On failure, o_Failed names the failed component under its resolved parent.
	// o_Dependencies collects the parents of links and components that .. discards. Changes to those entries can affect resolution even though
	// they are absent from the result.
	//
	// Use system calls directly because the kernel treats backslashes as part of a name and CFile's file operations treat them as separators.
	bool CFile::fs_ResolveDirectory(NStr::CStr const &_Path, NStr::CStr &o_Resolved, NStr::CStr &o_Failed, NContainer::TCSet<NStr::CStr> &o_Dependencies)
	{
		using namespace NStr;
		using namespace NContainer;

		long MaxLinks = ::sysconf(_SC_SYMLOOP_MAX);
		if (MaxLinks <= 0)
			MaxLinks = 40; // Linux does not report its limit through sysconf.

		auto fJoinComponents = [](TCVector<CStr> const &_Components) -> CStr
			{
				return "/" + CStr::fs_Join(_Components, "/");
			}
		;

		TCVector<CStr> Left; // The next component is at the back.
		auto fPushComponents = [&](CStr const &_Components)
			{
				Left.f_Insert(_Components.f_Split<true>("/").f_Reverse());
			}
		;
		fPushComponents(_Path);

		TCVector<CStr> Resolved;
		long nLinks = 0;
		while (!Left.f_IsEmpty())
		{
			CStr Component = Left.f_PopBack();
			CStr Directory = fJoinComponents(Resolved);
			CStr Path = CFile::fs_AppendPath(Directory, Component);

			// Looking up . and .. also requires search permission on the directory.
			struct ::stat Stats;
			if (::lstat(Path.f_GetStr(), &Stats) != 0)
			{
				o_Failed = Path;
				return false;
			}

			if (Component == ".")
				continue;

			if (Component == "..")
			{
				if (!Resolved.f_IsEmpty())
				{
					Resolved.f_PopBack();
					o_Dependencies[fJoinComponents(Resolved)];
				}
				continue;
			}

			if (S_ISDIR(Stats.st_mode))
			{
				Resolved.f_Insert(Component);
				continue;
			}

			if (!S_ISLNK(Stats.st_mode) || ++nLinks > MaxLinks)
			{
				o_Failed = Path;
				return false;
			}

			o_Dependencies[Directory];
			CStr Target;
			ssize_t TargetLength = ::readlink(Path.f_GetStr(), Target.f_GetStr(PATH_MAX + 1), PATH_MAX);
			if (TargetLength <= 0)
			{
				o_Failed = Path;
				return false;
			}

			Target.f_SetAt(TargetLength, 0);
			Target.f_TrimSize();
			if (Target.f_StartsWith("/"))
				Resolved.f_Clear();

			fPushComponents(Target);
		}

		o_Resolved = fJoinComponents(Resolved);
		return true;
	}
#endif

	bool CFile::fs_CanCreateSymbolicLink(EFileAttrib _Type, ESymbolicLinkFlag _Flags)
	{
		return NSys::NFile::fg_CanCreateSymbolicLink(_Type, _Flags);
	}

	void CFile::fs_WriteFile(NContainer::CByteVector const &_FileFrom, NStr::CStr const &_FileTo)
	{
		CFile OutFile;
		OutFile.f_Open(_FileTo, EFileOpen_Write | EFileOpen_ShareAll);
		OutFile.f_Write(_FileFrom.f_GetArray(), _FileFrom.f_GetLen());
		OutFile.f_Close();
	}

	void CFile::fs_WriteFileSecure(NContainer::CSecureByteVector const &_FileFrom, NStr::CStr const &_FileTo)
	{
		CFile OutFile;
		OutFile.f_Open(_FileTo, EFileOpen_Write | EFileOpen_ShareAll | EFileOpen_NoLocalCache);
		OutFile.f_Write(_FileFrom.f_GetArray(), _FileFrom.f_GetLen());
		OutFile.f_Close();
	}

	bool CFile::fs_FileIsSame(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName)
	{
		int32 nTimes = 20 * 30; // 30 seconds
		while (1)
		{
			try
			{
				return fsp_FileIsSame(_SourceData, _ToFileName);
			}
			catch (CExceptionFile const &)
			{
				if (--nTimes == 0)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	bool CFile::fs_FileIsSame(NContainer::CSecureByteVector const &_SourceData, NStr::CStr const &_ToFileName)
	{
		int32 nTimes = 20 * 30; // 30 seconds
		while (1)
		{
			try
			{
				return fsp_FileIsSame(_SourceData, _ToFileName);
			}
			catch (CExceptionFile const &)
			{
				if (--nTimes == 0)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	bool CFile::fsp_FileIsSame(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName)
	{
		NFile::CFile File;
		bool bChanged = false;

		if (!fs_FileExists(_ToFileName))
			return false;
		File.f_Open(_ToFileName, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);

		NStream::CFilePos FileLen = File.f_GetLength();
		if (NStream::CFilePos(_SourceData.f_GetLen()) != FileLen)
			bChanged = true;
		if (!bChanged && FileLen > 0)
		{
			NContainer::CByteVector DestData;
			DestData.f_SetLen(FileLen);
			File.f_Read(DestData.f_GetArray(), FileLen);

			if (NMemory::fg_MemCmp(DestData.f_GetArray(), _SourceData.f_GetArray(), FileLen) != 0)
				bChanged = true;
		}

		if (bChanged)
			return false;
		return true;
	}

	bool CFile::fsp_FileIsSame(NContainer::CSecureByteVector const &_SourceData, NStr::CStr const &_ToFileName)
	{
		NFile::CFile File;
		bool bChanged = false;

		if (!fs_FileExists(_ToFileName))
			return false;
		File.f_Open(_ToFileName, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);

		NStream::CFilePos FileLen = File.f_GetLength();
		if (NStream::CFilePos(_SourceData.f_GetLen()) != FileLen)
			bChanged = true;
		if (!bChanged && FileLen > 0)
		{
			NContainer::CSecureByteVector DestData;
			DestData.f_SetLen(FileLen);
			File.f_Read(DestData.f_GetArray(), FileLen);

			if (NMemory::fg_MemCmp(DestData.f_GetArray(), _SourceData.f_GetArray(), FileLen) != 0)
				bChanged = true;
		}

		if (bChanged)
			return false;
		return true;
	}

	NContainer::CByteVector CFile::fs_ReadFileTry(NStr::CStr const &_ToFileName)
	{
		int32 nTimes = 20 * 30; // 30 seconds
		while (1)
		{
			try
			{
				NFile::CFile File;
				File.f_Open(_ToFileName, EFileOpen_Read | EFileOpen_ShareAll);

				umint FileLen = File.f_GetLength();
				NContainer::CByteVector DestData;
				DestData.f_SetLen(FileLen);
				File.f_Read(DestData.f_GetArray(), FileLen);

				return DestData;
			}
			catch (CExceptionFile const &)
			{
				if (--nTimes == 0)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	auto CFile::fs_CopyFileDiff
		(
			NContainer::CByteVector const &_SourceData
			, NStr::CStr const &_ToFileName
			, NTime::CTime const &_FileTime
			, EFileAttrib _AddAttribs
			, NFunction::TCFunction<EDiffCopyChangeAction (CFile::EDiffCopyChange _Change, NStr::CStr const &_Source, NStr::CStr const &_Destination, NStr::CStr const &_Link)>
			const &_fOnChange
		)
		-> bool
	{
		int32 nTimes = 20 * 30; // 30 seconds
		while (1)
		{
			try
			{
				return fsp_CopyFileDiff(_SourceData, NStr::CStr(), _ToFileName, _FileTime, _AddAttribs, _fOnChange);
			}
			catch (CExceptionFile const &)
			{
				if (--nTimes == 0)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	// When _bSourceDataValid is false, _SourceData is empty and the differing source is read lazily if needed.
	// _pExpectedSourceIdentity binds reopened data to the caller's metadata; mismatches throw for caller retry.
	// _bFileTimeIsNow stamps after the data is secured, rather than using _FileTime.
	auto CFile::fsp_CopyFileDiff
		(
			NContainer::CByteVector const &_SourceData
			, NStr::CStr const &_FromFileName
			, NStr::CStr const &_ToFileName
			, NTime::CTime const &_FileTime
			, EFileAttrib _AddAttribs
			, NFunction::TCFunction<EDiffCopyChangeAction (EDiffCopyChange _Change, NStr::CStr const &_Source, NStr::CStr const &_Destination, NStr::CStr const &_Link)> const &_fOnChange
			, bool _bRemoveWriteProtection
			, bool _bSourceDataValid
			, CUniqueFileIdentifier const *_pExpectedSourceIdentity
			, bool _bFileTimeIsNow
		)
		-> bool
	{
		if (_bSourceDataValid && fsp_FileIsSame(_SourceData, _ToFileName))
		{
			if (_fOnChange)
				_fOnChange(EDiffCopyChange_NoChange, _FromFileName, _ToFileName, NStr::CStr());
			return false;
		}

		bool bExists = true;

		{
			NFile::CFile File;
			if (!CFile::fs_FileExists(_ToFileName, EFileAttrib_File))
				bExists = false;
		}

		EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

		if (_fOnChange)
		{
			if (bExists)
				Action = _fOnChange(EDiffCopyChange_FileChanged, _FromFileName, _ToFileName, NStr::CStr());
			else
				Action = _fOnChange(EDiffCopyChange_FileCreated, _FromFileName, _ToFileName, NStr::CStr());
		}

		if (Action == EDiffCopyChangeAction_Perform)
		{
			if (_bRemoveWriteProtection && CFile::fs_FileExists(_ToFileName, EFileAttrib_File))
			{
				// The destination may have disappeared since the existence check. Let the replacement report any failure.
				// If the attribute lookup fails, calling fs_MakeFileWritable could change a link target.
				bool bMakeWritable = false;
				try
				{
					if (CFile::fs_MakeFileWritableFollowsLink(CFile::fs_GetAttributesOnLink(_ToFileName)))
						CFile::fs_MakeLinkWritable(_ToFileName);
					else
						bMakeWritable = true;
				}
				catch (CExceptionFile const &)
				{
				}

				if (bMakeWritable)
					CFile::fs_MakeFileWritable(_ToFileName, true);
			}

			NStr::CStr TempFileName = CFile::fs_AppendPath(CFile::fs_GetPath(_ToFileName), NCryptography::fg_FastRandomID() + ".tmp");

			auto Cleanup = g_OnScopeExit / [&]
				{
					try
					{
						if (CFile::fs_FileExists(TempFileName))
							CFile::fs_DeleteFile(TempFileName);
					}
					catch (NFile::CExceptionFile const &)
					{
					}
				}
			;

			{
				// Cloning shares data blocks but must leave fresh-file metadata, matching the write fallback.
				bool bCloned = !_FromFileName.f_IsEmpty() && CFile::fs_TryCloneFileData(_FromFileName, TempFileName);

				// Reject path replacement between the metadata read and the clone. Callers must coordinate
				// in-place writes and ABA replacements themselves when they need a consistent snapshot.
				if (bCloned && _pExpectedSourceIdentity && CFile::fs_GetUniqueIdentifier(_FromFileName) != *_pExpectedSourceIdentity)
					DMibErrorFile(NStr::CStr::CFormat("Source '{}' was replaced while cloning it") << _FromFileName);

				NFile::CFile File;
				if (bCloned)
				{
					// The fresh file must remain readable by its owner for the attribute reopen.
					File.f_Open(TempFileName, EFileOpen_ReadAttribs | EFileOpen_WriteAttribs | EFileOpen_ShareRead);

					// Match the fixed default permissions applied by the fallback write open.
					File.f_SetAttributes(EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_GroupRead | EFileAttrib_EveryoneRead);
				}
				else
				{
					NContainer::CByteVector LazySourceData;
					if (!_bSourceDataValid)
					{
						NFile::CFile SourceFile;
						SourceFile.f_Open(_FromFileName, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);

						// The data handle must match the source of the caller's metadata.
						if (_pExpectedSourceIdentity && SourceFile.f_GetUniqueIdentifier() != *_pExpectedSourceIdentity)
							DMibErrorFile(NStr::CStr::CFormat("Source '{}' was replaced while copying it") << _FromFileName);

						umint SourceFileLen = SourceFile.f_GetLength();
						LazySourceData.f_SetLen(SourceFileLen);
						SourceFile.f_Read(LazySourceData.f_GetArray(), SourceFileLen);
					}

					NContainer::CByteVector const &SourceData = _bSourceDataValid ? _SourceData : LazySourceData;

					File.f_Open(TempFileName, EFileOpen_Write | EFileOpen_ShareRead | EFileOpen_NoLocalCache);
					File.f_Write(SourceData.f_GetArray(), SourceData.f_GetLen());
				}

				if (_AddAttribs != EFileAttrib_None)
				{
					EFileAttrib CurrentAttribs = File.f_GetAttributes();
					File.f_SetAttributes(CurrentAttribs | _AddAttribs);
				}

				// Take "now" after securing the data so a slow read does not backdate the copy.
				File.f_SetWriteTime(_bFileTimeIsNow ? NTime::CTime::fs_NowUTC() : _FileTime);
				File.f_Close();
			}

			CFile::fs_AtomicReplaceFile(TempFileName, _ToFileName);
			Cleanup.f_Clear();

			return true;
		}
		return false;
	}

	NTime::CTimeSpan CFile::fsp_GetDefaultFileChangedMargin()
	{
		return NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(2.05);
	}

	bool CFile::fsp_OpenFile(NFile::CFile &_File, NStr::CStr const &_FileName, EFileOpen _Open, NTime::CTime const &_FileTime)
	{
		_File.f_Open(NStr::CStr(_FileName), _Open);
		if (_File.f_GetLength() > 0 && (_File.f_GetWriteTime() - _FileTime) >= -fsp_GetDefaultFileChangedMargin())
			return false;
		return true;
	};

	bool CFile::fs_CopyFileDiffDate(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName, NTime::CTime const &_FileTime, EFileAttrib _AddAttribs)
	{
		int32 nTimes = 20 * 30; // 30 seconds
		while (1)
		{
			bool bChanged = false;
			try
			{
				return fsp_CopyFileDiffDate(_SourceData, _ToFileName, _FileTime, _AddAttribs, bChanged);
			}
			catch (CExceptionFile const &)
			{
				// The timestamp of a partial copy can make a retry skip the write.
				if (bChanged || --nTimes == 0)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	bool CFile::fsp_CopyFileDiffDate(NContainer::CByteVector const &_SourceData, NStr::CStr const &_ToFileName, NTime::CTime const &_FileTime, EFileAttrib _AddAttribs, bool &o_bChanged)
	{
		NFile::CFile File;
		NTime::CTime OldTime;
		if (NFile::CFile::fs_FileExists(_ToFileName))
		{
			File.f_Open(_ToFileName, EFileOpen_ReadAttribs | EFileOpen_ShareAll);

			OldTime = File.f_GetWriteTime();
			if (File.f_GetLength() > 0 && (OldTime - _FileTime) >= -fsp_GetDefaultFileChangedMargin())
				return false;
			File.f_Close();
		}

		if (fsp_FileIsSame(_SourceData, _ToFileName))
		{
			if ((_FileTime - OldTime) < -fsp_GetDefaultFileChangedMargin())
				return false;

			if (!fsp_OpenFile(File, _ToFileName, EFileOpen_ReadAttribs | EFileOpen_WriteAttribs, _FileTime))
				return false;

#ifdef DPlatformFamily_macOS
			// The initial time check requires a nonempty file. Skip an empty read-only copy within the margin here
			// because macOS rejects even an unchanged write time when UF_IMMUTABLE is set.
			if ((OldTime - _FileTime) >= -fsp_GetDefaultFileChangedMargin() && (File.f_GetAttributes() & EFileAttrib_ReadOnly))
				return false;
#endif

			File.f_SetWriteTime(_FileTime);
			return true;
		}

		if (!fsp_OpenFile(File, _ToFileName, EFileOpen_Read | EFileOpen_DontTruncate | EFileOpen_Write | EFileOpen_ShareRead, _FileTime))
			return false;

		NStream::CFilePos SourceLen = _SourceData.f_GetLen();
		File.f_SetPosition(0);
		File.f_SetLength(SourceLen);
		o_bChanged = true;
		File.f_Write(_SourceData.f_GetArray(), SourceLen);

		// Flush before setting the write time because a later write can overwrite it. Callers must serialize copies to the same path.
		File.f_FlushCache();

		auto fAddAttributes = [&]
			{
				if (_AddAttribs == EFileAttrib_None)
					return;

				EFileAttrib CurrentAttribs = File.f_GetAttributes();
				File.f_SetAttributes(CurrentAttribs | _AddAttribs);
			}
		;

#ifdef DPlatformFamily_Windows
		// Writing emulated attributes to an alternate data stream can change the file's write time.
		fAddAttributes();
		File.f_SetWriteTime(_FileTime);
#else
		// On macOS, making the file read-only sets UF_IMMUTABLE and prevents further time changes.
		File.f_SetWriteTime(_FileTime);
		fAddAttributes();
#endif

		File.f_Close();

		return true;
	}

	bool CFile::fs_CopyFileDiff(NStr::CStr const &_FromFileName, NStr::CStr const &_ToFileName, bool _bCopyDate)
	{
		int32 nTimes = 20 * 30; // 30 seconds
		while (1)
		{
			try
			{
				return fsp_CopyFileDiff(_FromFileName, _ToFileName, _bCopyDate, fg_Default());
			}
			catch (CExceptionFile const &)
			{
				if (--nTimes == 0)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	auto CFile::fsp_CopyFileDiff
		(
			NStr::CStr const &_FromFileName
			, NStr::CStr const &_ToFileName
			, bool _bCopyDate
			, NFunction::TCFunction<EDiffCopyChangeAction (EDiffCopyChange _Change, NStr::CStr const &_Source, NStr::CStr const &_Destination, NStr::CStr const &_Link)> const &_fOnChange
			, bool _bRemoveWriteProtection
		)
		-> bool
	{
		NFile::CFile File;
		File.f_Open(_FromFileName, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);
		umint FileLen = File.f_GetLength();
		EFileAttrib Attribs = File.f_GetAttributes() & EFileAttrib_Executable;

		bool bSourceDataValid = CFile::fs_FileExists(_ToFileName, EFileAttrib_File) && CMibFilePos(FileLen) == CFile::fs_GetFileSize(_ToFileName);

		NContainer::CByteVector SourceData;
		if (bSourceDataValid)
		{
			SourceData.f_SetLen(FileLen);
			File.f_Read(SourceData.f_GetArray(), FileLen);
		}

		// Cloning and lazy reads reopen the path; retain this identity to detect replacement.
		CUniqueFileIdentifier SourceIdentity = File.f_GetUniqueIdentifier();

		if (_bCopyDate)
			return fsp_CopyFileDiff(SourceData, _FromFileName, _ToFileName, File.f_GetWriteTime(), Attribs, _fOnChange, _bRemoveWriteProtection, bSourceDataValid, &SourceIdentity);
		else
			return fsp_CopyFileDiff(SourceData, _FromFileName, _ToFileName, NTime::CTime(), Attribs, _fOnChange, _bRemoveWriteProtection, bSourceDataValid, &SourceIdentity, true);
	}

	void CFile::fs_Touch(NStr::CStr const &_File)
	{
		if (CFile::fs_FileExists(_File))
		{
			NFile::CFile Temp;
			Temp.f_Open(_File, EFileOpen_ShareAll | EFileOpen_WriteAttribs | EFileOpen_ReadAttribs | EFileOpen_NoLocalCache);
			Temp.f_SetWriteTime(NTime::CTime::fs_NowUTC());
		}
		else
		{
			NFile::CFile Temp;
			Temp.f_Open(_File, EFileOpen_ShareAll | EFileOpen_Write | EFileOpen_DontTruncate | EFileOpen_NoLocalCache);
		}
	}

	void CFile::fs_RenameFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		NSys::NFile::fg_Rename(_FileFrom, _FileTo);
	}

	void CFile::fs_AtomicReplaceFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo)
	{
		NSys::NFile::fg_AtomicReplace(_FileFrom, _FileTo);
	}

	void CFile::fs_RenameFile(NStr::CStr const &_FileFrom, NStr::CStr const &_FileTo, CFileProgress &_Progress)
	{
		NSys::NFile::fg_Rename(_FileFrom, _FileTo, _Progress);
	}

	void CFile::fs_CreateDirectory(NStr::CStr const &_Path)
	{
		NSys::NFile::fg_CreateDirectory(_Path);
	}

	/// _Attributes sets the creation mode for _Path. _ParentAttributes sets the mode for each missing parent.
	/// Unless the corresponding argument includes EFileAttrib_UnixAttributesValid, the mode is 0775 on POSIX and the permissions are inherited on Windows.
	/// The requested parent mode must grant the owner write and search permissions even if all parents exist.
	/// On POSIX, the umask can restrict both modes. On Linux, a parent directory's default ACL takes precedence over the umask.
	/// Existing directories keep their permissions. Windows ignores the modes when Unix permissions are disabled, and can return successfully if a file
	/// already exists at _Path.
	void CFile::fs_CreateDirectory(NStr::CStr const &_Path, EFileAttrib _Attributes, EFileAttrib _ParentAttributes)
	{
		NSys::NFile::fg_CreateDirectory(_Path, _Attributes, _ParentAttributes);
	}

	void CFile::fs_CreateDirectoryForFile(NStr::CStr const &_Path)
	{
		NSys::NFile::fg_CreateDirectory(CFile::fs_GetPath(_Path));
	}

	void CFile::fs_DeleteFile(NStr::CStr const &_File)
	{
		NSys::NFile::fg_Delete(_File);
	}

	void CFile::fs_DeleteDirectory(NStr::CStr const &_File)
	{
		NSys::NFile::fg_DeleteDirectory(_File);
	}

	void CFile::fs_CreateDirectory(NStr::CStrNonTracked const &_Path)
	{
		NSys::NFile::fg_CreateDirectory(_Path);
	}

	void CFile::fs_DeleteFile(NStr::CStrNonTracked const &_File)
	{
		NSys::NFile::fg_Delete(_File);
	}

	void CFile::fs_DeleteDirectory(NStr::CStrNonTracked const &_File)
	{
		NSys::NFile::fg_DeleteDirectory(_File);
	}

	void CFile::fs_SetCurrentDirectory(NStr::CStr const &_Directory)
	{
		return NSys::NFile::fg_SetCurrentDirectory(_Directory);
	}

	ch8 const *CFile::fs_GetDllExtension()
	{
		return NSys::NFile::fg_GetDllExtension();
	}

	NStr::CStr CFile::fs_GetProgramPath()
	{
		return NSys::NFile::fg_GetProgramPath();
	}

	NStr::CStr CFile::fs_GetOriginalProgramPath()
	{
		auto CanonicalPath = CFile::fs_GetProgramPath();
		auto CommandLineArgs = fg_GetSys()->f_GetCommandLineArgs();
		if (CommandLineArgs.f_IsEmpty())
			return CanonicalPath;

		auto OriginalPath = CFile::fs_GetFullPath(CFile::fs_GetFile(CommandLineArgs[0]), CFile::fs_GetPath(CanonicalPath));

		if (CFile::fs_FileExists(OriginalPath))
			return OriginalPath;
		else
			return CanonicalPath;
	}

	NStr::CStr CFile::fs_GetProgramPathForExecutabelContents()
	{
		return NSys::NFile::fg_GetProgramPathForExecutableContents();
	}

	NStr::CStr CFile::fs_GetProgramDirectory()
	{
		return NSys::NFile::fg_GetProgramDirectory();
	}

	NStr::CStr CFile::fs_GetCurrentDirectory()
	{
		return NSys::NFile::fg_GetCurrentDirectory();
	}

	NStr::CStr CFile::fs_GetUserProgramDirectory()
	{
		return NSys::NFile::fg_GetUserProgramDirectory();
	}

	NStr::CStr CFile::fs_GetUserLocalProgramDirectory()
	{
		return NSys::NFile::fg_GetUserLocalProgramDirectory();
	}

	NMib::NStr::CStr CFile::fs_GetUserLocalProgramCacheDirectory()
	{
		return NSys::NFile::fg_GetUserLocalProgramCacheDirectory();
	}

	NStr::CStr CFile::fs_GetTemporaryDirectory()
	{
		return NSys::NFile::fg_GetTemporaryDirectory();
	}

	NStr::CStr CFile::fs_GetRawTemporaryDirectory()
	{
		return NSys::NFile::fg_GetRawTemporaryDirectory();
	}

	NStr::CStr CFile::fs_GetModulePath(void *_pCode)
	{
		return NSys::NFile::fg_GetModulePath(_pCode);
	}

	NStr::CStr CFile::fs_GetUserHomeDirectory()
	{
		return NSys::NFile::fg_GetUserHomeDirectory();
	}

	NStr::CStr CFile::fs_GetLogDirectory()
	{
		return NSys::NFile::fg_GetLogDirectory();
	}

	NStr::CStr CFile::fs_GetProgramRoot()
	{
		return fg_GetSys()->f_GetProgramRoot();
	}

	NStr::CStrNonTracked CFile::fs_GetProgramRootNonTracked()
	{
		return fg_GetSys()->f_GetProgramRootNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetProgramPathNonTracked()
	{
		return NSys::NFile::fg_GetProgramPathNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetProgramDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetProgramDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetCurrentDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetCurrentDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetUserProgramDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetUserProgramDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetUserLocalProgramDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetUserLocalProgramDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetUserLocalProgramCacheDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetUserLocalProgramCacheDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetTemporaryDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetTemporaryDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetRawTemporaryDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetRawTemporaryDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetModulePathNonTracked(void *_pCode)
	{
		return NSys::NFile::fg_GetModulePathNonTracked(_pCode);
	}

	NStr::CStrNonTracked CFile::fs_GetUserHomeDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetUserHomeDirectoryNonTracked();
	}

	NStr::CStrNonTracked CFile::fs_GetLogDirectoryNonTracked()
	{
		return NSys::NFile::fg_GetLogDirectoryNonTracked();
	}

	NMib::NStream::CFilePos CFile::fs_GetFreeSpace(NMib::NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetFreeSpace(_Path);
	}

	NMib::NStream::CFilePos CFile::fs_GetUsedSpace(NMib::NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetUsedSpace(_Path);
	}

	NMib::NStream::CFilePos CFile::fs_GetTotalSpace(NMib::NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetTotalSpace(_Path);
	}

	NContainer::TCVector<NStr::CStr> CFile::fs_GetMounts(EFileMountType _Types)
	{
		return NSys::NFile::fg_GetMounts(_Types);
	}

	bool CFile::fs_FileExists(NStr::CStr const &_File, EFileAttrib _AttribMask)
	{
		return NSys::NFile::fg_FileExists(_File, _AttribMask);
	}

	bool CFile::fs_FileExists(NStr::CStrNonTracked const &_File, EFileAttrib _AttribMask)
	{
		return NSys::NFile::fg_FileExists(_File, _AttribMask);
	}

	ECheckFileRights CFile::fs_CheckFileRights(NStr::CStr const &_File, EFileRight _Rights)
	{
		return NSys::NFile::fg_CheckFileRights(_File, _Rights);
	}

	CFile::CFindFilesOptions::CFindFilesOptions(NStr::CStr const &_Path, bool _bRecursive)
		: m_Path(_Path)
		, m_bRecursive(_bRecursive)
	{
	}

	namespace
	{
		auto fg_DefaultFindFilter(CFile::CFindFilesOptions const *_pOptions, NFunction::TCFunctionNoAlloc<void (NStr::CStr const &_Path, EFileAttrib _Attribs)> const *_pOnAdd)
			-> NFunction::TCFunctionNoAlloc<bool (NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse)>
		{
			NStr::CStr Pattern = CFile::fs_GetFile(_pOptions->m_Path);
			return [=](NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse) -> bool
				{
					if (!_pOptions->m_ExcludePatterns.f_IsEmpty())
					{
						for (auto const &Pattern : _pOptions->m_ExcludePatterns)
						{
							if (NStr::fg_StrMatchWildcard(_FileName.f_GetStr(), Pattern.f_GetStr()) == NStr::EMatchWildcardResult_WholeStringMatchedAndPatternExhausted)
								return false;
						}
					}
					if ((_Attribs & EFileAttrib_Directory) && !(_Attribs & EFileAttrib_Link))
					{
						if ((_Attribs & _pOptions->m_AttribMask) || ((_pOptions->m_AttribMask & EFileAttrib_File) && !(_Attribs & EFileAttrib_Directory)))
						{
							if (_bPreRecurse == !(_pOptions->m_AttribMask & EFileAttrib_FindDirectoryLast))
							{
								if
								(
									NStr::fg_StrMatchWildcard(CFile::fs_GetFile(_FileName).f_GetStr(), Pattern.f_GetStr()) == NStr::EMatchWildcardResult_WholeStringMatchedAndPatternExhausted
								)
								{
									(*_pOnAdd)(_FileName, _Attribs);
								}
							}
						}
						return _pOptions->m_bFollowLinks || !(_Attribs & EFileAttrib_Link);
					}
					else
					{
						if ((_Attribs & _pOptions->m_AttribMask) || ((_pOptions->m_AttribMask & EFileAttrib_File) && !(_Attribs & EFileAttrib_Directory)))
							(*_pOnAdd)(_FileName, _Attribs);
						return false;
					}
				}
			;
		}
	}

	NContainer::TCVector<NStr::CStr> CFile::fs_FindFiles(NStr::CStr const &_FindPath, EFileAttrib _AttribMask, bool _bRecursive, bool _bFollowLinks)
	{
		NContainer::TCVector<NStr::CStr> Files;

		NFunction::TCFunctionNoAlloc<void (NStr::CStr const &_Path, EFileAttrib _Attribs)> fFoundFile = [&](NStr::CStr const &_Path, EFileAttrib _Attribs)
			{
				Files.f_Insert(_Path);
			}
		;

		CFindFilesOptions Options(_FindPath, _bRecursive);
		Options.m_AttribMask = _AttribMask;
		Options.m_bFollowLinks = _bFollowLinks;

		fg_FindFiles(_FindPath, fg_DefaultFindFilter(&Options, &fFoundFile), true, _bRecursive);

		return Files;
	}

	NContainer::TCVector<CFile::CFoundFile> CFile::fs_FindFiles(CFindFilesOptions const &_Options)
	{
		NContainer::TCVector<CFoundFile> Files;

		NFunction::TCFunctionNoAlloc<void (NStr::CStr const &_Path, EFileAttrib _Attribs)> fFoundFile = [&](NStr::CStr const &_Path, EFileAttrib _Attribs)
			{
				CFoundFile &Found = Files.f_Insert();
				Found.m_Path = _Path;
				Found.m_Attribs = EFileAttrib(_Attribs);
			}
		;

		fg_FindFiles(_Options.m_Path, fg_DefaultFindFilter(&_Options, &fFoundFile), true, _Options.m_bRecursive, _Options.m_fCheckAbort);

		return Files;
	}

	NContainer::TCVector<CFile::CFoundFile> CFile::fs_FindFilesEx(NStr::CStr const &_FindPath, EFileAttrib _AttribMask, bool _bRecursive, bool _bFollowLinks)
	{
		NContainer::TCVector<CFoundFile> Files;

		NFunction::TCFunctionNoAlloc<void (NStr::CStr const &_Path, EFileAttrib _Attribs)> fFoundFile = [&](NStr::CStr const &_Path, EFileAttrib _Attribs)
			{
				CFoundFile &Found = Files.f_Insert();
				Found.m_Path = _Path;
				Found.m_Attribs = EFileAttrib(_Attribs);
			}
		;

		CFindFilesOptions Options(_FindPath, _bRecursive);
		Options.m_AttribMask = _AttribMask;
		Options.m_bFollowLinks = _bFollowLinks;

		fg_FindFiles(_FindPath, fg_DefaultFindFilter(&Options, &fFoundFile), true, _bRecursive);

		return Files;
	}

	void CFile::fs_FindFilesGeneral
		(
			NStr::CStr const &_FindPath
			, NFunction::TCFunction<bool (NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse)> const &_fFoundFile
			, bool _bRecurse
		)
	{
		fg_FindFiles
			(
				_FindPath
				, [&_fFoundFile](NStr::CStr const &_FileName, EFileAttrib _Attribs, bool _bPreRecurse) -> bool
				{
					return _fFoundFile(_FileName, _Attribs, _bPreRecurse);
				}
				, false
				, _bRecurse
			)
		;
	}

	// Collapse empty, . and .. components without looking up the path. Preserve spaces in names and keep the trailing slash if names remain.
	// Keep unmatched .. components in relative paths and discard them at an absolute root. If all components collapse, return the root for
	// an absolute path or an empty string for a relative path.
	NStr::CStr CFile::fs_CondensePath(NStr::CStr const &_Path)
	{
		if (_Path.f_IsEmpty())
			return _Path;

		NStr::CStr Path = _Path;
		fg_StrReplaceChar(Path, '\\', '/');

		NStr::CStr Prefix = fg_ExtractPathRoot(Path);
		bool bTrailingSlash = !Path.f_IsEmpty() && fg_Const(Path)[Path.f_GetLen() - 1] == '/';

		// Keep Path unchanged while the component spans refer to its buffer.
		umint iHead = 0;
		umint SectionsCharCount = 0;
		NContainer::TCVector<NStr::CStrSpan> Sections;

		auto fIsDotDot = [](NStr::CStrSpan const &_Section)
			{
				return _Section.f_GetLen() == 2 && _Section.f_GetStr()[0] == '.' && _Section.f_GetStr()[1] == '.';
			}
		;

		NStr::CStr::CChar const *pParse = Path.f_GetStr();
		NStr::CStr::CChar const *pParseEnd = pParse + Path.f_GetLen();
		while (pParse < pParseEnd)
		{
			umint nLeft = pParseEnd - pParse;
			aint iSeparator = NStr::fg_StrFindCharLengthAware<false>(pParse, '/', nLeft);
			umint nSection = iSeparator < 0 ? nLeft : umint(iSeparator);

			NStr::CStrSpan Section(pParse, nSection);
			pParse += nSection + 1;

			if (nSection == 0 || (nSection == 1 && Section.f_GetStr()[0] == '.'))
				continue;

			if (fIsDotDot(Section))
			{
				if (iHead && !fIsDotDot(Sections[iHead - 1]))
				{
					--iHead;
					SectionsCharCount -= Sections[iHead].f_GetLen();
					continue;
				}

				if (!Prefix.f_IsEmpty())
					continue;
			}

			if (Sections.f_GetLen() == iHead)
				Sections.f_Insert(Section);
			else
				Sections[iHead] = Section;

			SectionsCharCount += Section.f_GetLen();
			++iHead;
		}

		if (iHead == 0)
			return Prefix;

		NStr::CStr Out;
		umint const nOutChars = Prefix.f_GetLen() + SectionsCharCount + (iHead - 1) + (bTrailingSlash ? 1 : 0);
		Out.f_Reserve(nOutChars);
		{
			NStr::CStr::CAppender Appender(Out);
			Appender += Prefix;
			for (umint iSection = 0; iSection < iHead; ++iSection)
			{
				if (iSection)
					Appender.f_AddChar('/');
				Appender.f_AddString(Sections[iSection].f_GetStr(), Sections[iSection].f_GetLen());
			}

			if (bTrailingSlash)
				Appender.f_AddChar('/');
		}

		return Out;
	}

	CMibFilePos CFile::fs_GetFileSize(NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetSize(_Path);
	}

	NStr::CStr CFile::fs_GetOwner(NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetOwner(_Path);
	}

	NStr::CStr CFile::fs_GetGroup(NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetGroup(_Path);
	}

	NStr::CStr CFile::fs_GetOwnerOnLink(NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetOwnerOnLink(_Path);
	}

	NStr::CStr CFile::fs_GetGroupOnLink(NStr::CStr const &_Path)
	{
		return NSys::NFile::fg_GetGroupOnLink(_Path);
	}

	void CFile::fs_SetOwner(NStr::CStr const &_Path, NStr::CStr const &_Owner)
	{
		NSys::NFile::fg_SetOwner(_Path, _Owner);
	}

	void CFile::fs_SetGroup(NStr::CStr const &_Path, NStr::CStr const &_Group)
	{
		NSys::NFile::fg_SetGroup(_Path, _Group);
	}

	void CFile::fs_SetOwnerOnLink(NStr::CStr const &_Path, NStr::CStr const &_Owner)
	{
		NSys::NFile::fg_SetOwnerOnLink(_Path, _Owner);
	}

	void CFile::fs_SetGroupOnLink(NStr::CStr const &_Path, NStr::CStr const &_Group)
	{
		NSys::NFile::fg_SetGroupOnLink(_Path, _Group);
	}

#ifdef DPlatformFamily_Windows
	// Setting all attributes could clear flags missing from the listing.
	static void fg_SetPermissions(NStr::CStr const &_Path, EFileAttrib _Attributes, bool _bOnLink, EFileAttrib _Listed)
	{
		NStr::CWStr Path = NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path);

		// An emulated link's stream may become unreadable after the parent DACL changes.
		if (DWORD Error = NMib::NPlatform::fg_UnixPermissions_SetMode(Path, _Attributes, _bOnLink, _Listed))
			DMibErrorFile(NStr::CStr::CFormat("Could not set permissions on '{}' (error {})") << _Path << NMib::NPlatform::fg_Win32_GetLastErrorStr(Error));
	}
#endif

	bool CFile::fs_SetUnixAttributesRecursive(NStr::CStr const &_Path, EFileAttrib _FileAttributes, EFileAttrib _DirectoryAttributes, bool _bFollowLinks)
	{
		auto SourceAttribs = CFile::fs_GetAttributes(_Path);
		bool bIsDirectory = (SourceAttribs & EFileAttrib_Directory) != 0;
		bool bIsLink = (SourceAttribs & EFileAttrib_Link) != 0;

		bool bRet = false;

		// Inheritance can change a child's mode between listing and updating it.
		auto fSetAttributes = [&](NStr::CStr const &_Path, EFileAttrib _Attributes, EFileAttrib _Previous)
			{
				EFileAttrib Wanted = _Attributes & EFileAttrib_AllUnixPermissions;
				bool bChanged = (fs_GetAttributes(_Path) & EFileAttrib_AllUnixPermissions) != Wanted;
#ifdef DPlatformFamily_Windows
				bChanged = bChanged || (_Previous & EFileAttrib_AllUnixPermissions) != Wanted;
#endif
				bRet = bRet || bChanged;
#ifdef DPlatformFamily_Windows
				if (NMib::NPlatform::g_bUnixPermissions)
				{
					// The same mode can grant different access under the new parent DACL.
					fg_SetPermissions(_Path, _Attributes, false, _Previous);
					return;
				}
#endif
				if (bChanged)
					fs_SetAttributes(_Path, EFileAttrib_UnixAttributesValid | _Attributes);
			}
		;

		auto fSetAttributesOnLink = [&](NStr::CStr const &_Path, EFileAttrib _Attributes, EFileAttrib _Previous)
			{
				EFileAttrib Current = fs_GetAttributesOnLink(_Path);
#ifdef DPlatformFamily_Linux
				if (Current & EFileAttrib_Link)
					return; // Linux cannot apply a different link mode, so the mismatch would persist.
#endif
				bool bChanged = (Current & EFileAttrib_AllUnixPermissions) != (_Attributes & EFileAttrib_AllUnixPermissions);
				bRet = bRet || bChanged;
#ifdef DPlatformFamily_Windows
				if (NMib::NPlatform::g_bUnixPermissions)
				{
					// A matching mode can hide a grant that still lets someone else replace the link.
					bRet = bRet || (_Previous & EFileAttrib_AllUnixPermissions) != (_Attributes & EFileAttrib_AllUnixPermissions);
					fg_SetPermissions(_Path, _Attributes, true, _Previous);
					return;
				}
#endif
				if (bChanged)
					fs_SetAttributesOnLink(_Path, EFileAttrib_UnixAttributesValid | _Attributes);
			}
		;

		auto fSetOnDirectory = [&](NStr::CStr const &_Path, EFileAttrib _CurrentAttribs)
			{
				if (_CurrentAttribs & EFileAttrib_Link)
				{
					fSetAttributesOnLink(_Path, _FileAttributes, _CurrentAttribs);
					if (_bFollowLinks && !(_CurrentAttribs & EFileAttrib_EmulatedLink))
						fSetAttributes(_Path, _DirectoryAttributes, fs_GetAttributes(_Path));
				}
				else
					fSetAttributes(_Path, _DirectoryAttributes, _CurrentAttribs);
			}
		;

		auto fSetOnFile = [&](NStr::CStr const &_Path, EFileAttrib _CurrentAttribs)
			{
				if (_CurrentAttribs & EFileAttrib_Link)
				{
					fSetAttributesOnLink(_Path, _FileAttributes, _CurrentAttribs);
					if (_bFollowLinks && !(_CurrentAttribs & EFileAttrib_EmulatedLink))
						fSetAttributes(_Path, _FileAttributes, fs_GetAttributes(_Path));
				}
				else
					fSetAttributes(_Path, _FileAttributes, _CurrentAttribs);
			}
		;

		// fs_GetAttributes can report the target's mode when the root is a link.
		EFileAttrib RootAttribs = SourceAttribs;
		if (bIsLink)
			RootAttribs = (SourceAttribs & ~EFileAttrib_AllUnixPermissions) | (fs_GetAttributesOnLink(_Path) & EFileAttrib_AllUnixPermissions);

		if (bIsDirectory && (!bIsLink || _bFollowLinks))
		{
			NContainer::TCVector<CFile::CFoundFile> SourceFiles = CFile::fs_FindFilesEx(_Path + "/*", EFileAttrib_File, true, _bFollowLinks);
			NContainer::TCVector<CFile::CFoundFile> SourceDirectories = CFile::fs_FindFilesEx(_Path + "/*", EFileAttrib_Directory, true, _bFollowLinks);

			auto fSetOnDirectories = [&]
				{
					for (auto &Directory : SourceDirectories)
						fSetOnDirectory(Directory.m_Path, Directory.m_Attribs);
				}
			;

			fSetOnDirectory(_Path, RootAttribs);

#ifdef DPlatformFamily_Windows
			// Build child ACLs against the new parent permissions.
			SourceDirectories.f_Sort();
			fSetOnDirectories();
#endif

			for (auto &File : SourceFiles)
				fSetOnFile(File.m_Path, File.m_Attribs);

#ifndef DPlatformFamily_Windows
			fSetOnDirectories();
#endif
		}
		else
			fSetOnFile(_Path, RootAttribs);

		return bRet;
	}

	bool CFile::fs_SetOwnerAndGroupRecursive(NStr::CStr const &_Path, NStr::CStr const &_Owner, NStr::CStr const &_Group, bool _bFollowLinks)
	{
		auto SourceAttribs = CFile::fs_GetAttributes(_Path);
		bool bIsDirectory = (SourceAttribs & EFileAttrib_Directory) != 0;
		bool bIsLink = (SourceAttribs & EFileAttrib_Link) != 0;

		bool bRet = false;

		auto fGetOwner = [&](NStr::CStr const &_Path) -> NStr::CStr
			{
				try
				{
					return fs_GetOwner(_Path);
				}
				catch (NMib::NException::CException const &)
				{
				}

				return NStr::CStr();
			}
		;
		auto fGetGroup = [&](NStr::CStr const &_Path) -> NStr::CStr
			{
				try
				{
					return fs_GetGroup(_Path);
				}
				catch (NMib::NException::CException const &)
				{
				}

				return NStr::CStr();
			}
		;
		auto fGetOwnerOnLink = [&](NStr::CStr const &_Path) -> NStr::CStr
			{
				try
				{
					return fs_GetOwnerOnLink(_Path);
				}
				catch (NMib::NException::CException const &)
				{
				}

				return NStr::CStr();
			}
		;
		auto fGetGroupOnLink = [&](NStr::CStr const &_Path) -> NStr::CStr
			{
				try
				{
					return fs_GetGroupOnLink(_Path);
				}
				catch (NMib::NException::CException const &)
				{
				}

				return NStr::CStr();
			}
		;

		// The Windows setters skip matching SIDs. On Unix, chown can clear setuid or setgid even if the account stays the same.
		auto fIsChange = [](NStr::CStr const &_Previous, auto const &_fGetCurrent, NStr::CStr const &_Path) -> bool
			{
#ifdef DPlatformFamily_Windows
				return !_Previous || _fGetCurrent(_Path) != _Previous;
#else
				return true;
#endif
			}
		;
		auto fSetOwnerAndGroup = [&](NStr::CStr const &_Path) -> bool
			{
				bool bChanged = false;
				if (!_Owner.f_IsEmpty())
				{
					if (NStr::CStr Previous = fGetOwner(_Path); Previous != _Owner)
					{
						fs_SetOwner(_Path, _Owner);
						bChanged = bChanged || fIsChange(Previous, fGetOwner, _Path);
					}
				}
				if (!_Group.f_IsEmpty())
				{
					if (NStr::CStr Previous = fGetGroup(_Path); Previous != _Group)
					{
						fs_SetGroup(_Path, _Group);
						bChanged = bChanged || fIsChange(Previous, fGetGroup, _Path);
					}
				}
				bRet = bRet || bChanged;

				return bChanged;
			}
		;

		auto fSetOwnerAndGroupOnLink = [&](NStr::CStr const &_Path) -> bool
			{
				bool bChanged = false;
				if (!_Owner.f_IsEmpty())
				{
					if (NStr::CStr Previous = fGetOwnerOnLink(_Path); Previous != _Owner)
					{
						fs_SetOwnerOnLink(_Path, _Owner);
						bChanged = bChanged || fIsChange(Previous, fGetOwnerOnLink, _Path);
					}
				}
				if (!_Group.f_IsEmpty())
				{
					if (NStr::CStr Previous = fGetGroupOnLink(_Path); Previous != _Group)
					{
						fs_SetGroupOnLink(_Path, _Group);
						bChanged = bChanged || fIsChange(Previous, fGetGroupOnLink, _Path);
					}
				}
				bRet = bRet || bChanged;

				return bChanged;
			}
		;

		if (bIsDirectory && !bIsLink)
		{
			NContainer::TCVector<CFile::CFoundFile> SourceFiles = CFile::fs_FindFilesEx(_Path + "/*", EFileAttrib_File, true, false);
			NContainer::TCVector<CFile::CFoundFile> SourceDirectories = CFile::fs_FindFilesEx(_Path + "/*", EFileAttrib_Directory, true, false);

#ifdef DPlatformFamily_Windows
			// An unreadable DACL can look like mode 0000. Check the owner before changing inherited access.
			NContainer::TCSet<NStr::CStr> Unreadable;
			for (auto *pFiles : {&SourceFiles, &SourceDirectories})
			{
				for (auto &File : *pFiles)
				{
					bool bIsLink = (File.m_Attribs & EFileAttrib_Link) != 0;
					if (!(File.m_Attribs & EFileAttrib_AllUnixPermissions) && !(bIsLink ? fGetOwnerOnLink(File.m_Path) : fGetOwner(File.m_Path)))
						Unreadable[File.m_Path];
				}
			}
#endif
			NContainer::TCSet<NStr::CStr> ChangedDirectories;
			auto fSetOnFound = [&](CFoundFile const &_File)
				{
#ifdef DPlatformFamily_Windows
					EFileAttrib Permissions = _File.m_Attribs & EFileAttrib_AllUnixPermissions;
					bool bParentChanged = ChangedDirectories.f_FindEqual(fs_GetPath(_File.m_Path)) != nullptr;
					bool bRestorePermissions = bParentChanged && (fs_GetSupportedAttributes() & EFileAttrib_AllUnixPermissions) && !Unreadable.f_FindEqual(_File.m_Path);
#endif
					bool bIsLink = (_File.m_Attribs & EFileAttrib_Link) != 0;
					bool bIsUnfollowedLink = bIsLink && !_bFollowLinks;
					bool bChanged = bIsUnfollowedLink ? fSetOwnerAndGroupOnLink(_File.m_Path) : fSetOwnerAndGroup(_File.m_Path);

#ifdef DPlatformFamily_Windows
					bool bChangedAccount = bChanged && (!bIsLink || bIsUnfollowedLink);
					bChanged = bChanged || bParentChanged; // Inheritance can reach children through a directory with an unreadable DACL.

					// A link's saved mode belongs to the link even when we change its target's owner.
					if (bRestorePermissions)
					{
						try
						{
							fg_SetPermissions(_File.m_Path, _File.m_Attribs, bIsLink, _File.m_Attribs);
						}
						catch (CExceptionFile const &)
						{
							// A caller may be unable to reapply a mode that still matches.
							if (bChangedAccount || ((bIsLink ? fs_GetAttributesOnLink(_File.m_Path) : fs_GetAttributes(_File.m_Path)) & EFileAttrib_AllUnixPermissions) != Permissions)
								throw;
						}
					}
#endif

					if (bChanged && !bIsLink && (_File.m_Attribs & EFileAttrib_Directory))
						ChangedDirectories[_File.m_Path];
				}
			;

			if (fSetOwnerAndGroup(_Path))
			{
				// Parent lookups need the normalized path spelling used in the listing.
				NStr::CStr Root;
				for (auto *pFiles : {&SourceFiles, &SourceDirectories})
				{
					for (auto &File : *pFiles)
					{
						NStr::CStr Directory = fs_GetPath(File.m_Path);
						if (!Root || Directory.f_GetLen() < Root.f_GetLen())
							Root = Directory;
					}
				}
				ChangedDirectories[Root];
			}

			// Changing ownership through a link first could hide the change when we visit the directory and skip restoring child modes.
			SourceDirectories.f_Sort();
			for (bool bLinks : {false, true})
			{
				for (auto &Directory : SourceDirectories)
				{
					if (((Directory.m_Attribs & EFileAttrib_Link) != 0) == bLinks)
						fSetOnFound(Directory);
				}
			}

			for (auto &File : SourceFiles)
				fSetOnFound(File);
		}
		else
		{
			if (SourceAttribs & EFileAttrib_Link && !_bFollowLinks)
				fSetOwnerAndGroupOnLink(_Path);
			else
			{
				if (CFile::fs_FileExists(_Path, EFileAttrib_File | EFileAttrib_Directory))
					fSetOwnerAndGroup(_Path);
			}
		}
		return bRet;
	}

	bool CFile::fs_SetOwnerRecursive(NStr::CStr const &_Path, NStr::CStr const &_Owner, bool _bFollowLinks)
	{
		return fs_SetOwnerAndGroupRecursive(_Path, _Owner, "", _bFollowLinks);
	}

	bool CFile::fs_SetGroupRecursive(NStr::CStr const &_Path, NStr::CStr const &_Group, bool _bFollowLinks)
	{
		return fs_SetOwnerAndGroupRecursive(_Path, "", _Group, _bFollowLinks);
	}

	template <typename tf_CHash>
	static typename tf_CHash::CMessageDigest fg_GetFileChecksum(tf_CHash &_Hash, CFile &_File, NStream::CFilePos _FileLength)
	{
		CFileIoTempBuffer Buffer;

		while (_FileLength)
		{
			auto BufferResult = Buffer.f_UseBuffer(_FileLength);
			_File.f_Read(BufferResult.m_pBuffer, BufferResult.m_nBytes);
			_Hash.f_AddData(BufferResult.m_pBuffer, BufferResult.m_nBytes);

			_FileLength -= BufferResult.m_nBytes;
		}

		return _Hash;
	}

	template <typename tf_CHash>
	static typename tf_CHash::CMessageDigest fg_GetFileChecksum(NStr::CStr const &_Path, CFile::TCFileChecksumState<tf_CHash> *o_pState, NStream::CFilePos _FileLength)
	{
		CFile *pFile = nullptr;
		CFile LocalFile;

		if (o_pState)
			pFile = &(*o_pState->m_pFile);
		else
			pFile = &LocalFile;

		auto &File = *pFile;

		if (!File.f_IsValid())
			File.f_Open(_Path, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);

		CMibFilePos Length;
		if (_FileLength >= 0)
			Length = _FileLength;
		else
			Length = File.f_GetLength();

		if (o_pState)
			o_pState->m_Length = Length;

		tf_CHash Hash;

		fg_GetFileChecksum(Hash, File, Length);

		if (o_pState)
			o_pState->m_Hash = Hash;

		return Hash;
	}

	NCryptography::CHashDigest_MD5 CFile::fs_GetFileChecksum(NStr::CStr const &_Path, CFileChecksumState_MD5 *o_pState, NStream::CFilePos _FileLength)
	{
		return fg_GetFileChecksum<NCryptography::CHash_MD5>(_Path, o_pState, _FileLength);
	}

	NCryptography::CHashDigest_SHA256 CFile::fs_GetFileChecksum_SHA256(NStr::CStr const &_Path, CFileChecksumState_SHA256 *o_pState, NStream::CFilePos _FileLength)
	{
		return fg_GetFileChecksum<NCryptography::CHash_SHA256>(_Path, o_pState, _FileLength);
	}

	NCryptography::CHashDigest_SHA512 CFile::fs_GetFileChecksum_SHA512(NStr::CStr const &_Path, CFileChecksumState_SHA512 *o_pState, NStream::CFilePos _FileLength)
	{
		return fg_GetFileChecksum<NCryptography::CHash_SHA512>(_Path, o_pState, _FileLength);
	}

	NCryptography::CHashDigest_SHA256 CFile::fs_GetFileChecksum_SHA256(CFile &_File, NStream::CFilePos _FileLength)
	{
		CMibFilePos Length;
		if (_FileLength >= 0)
			Length = _FileLength;
		else
			Length = _File.f_GetLength();

		NCryptography::CHash_SHA256 Hash;
		return fg_GetFileChecksum(Hash, _File, Length);
	}

	NCryptography::CHashDigest_SHA512 CFile::fs_GetFileChecksum_SHA512(CFile &_File, NStream::CFilePos _FileLength)
	{
		CMibFilePos Length;
		if (_FileLength >= 0)
			Length = _FileLength;
		else
			Length = _File.f_GetLength();

		NCryptography::CHash_SHA512 Hash;
		return fg_GetFileChecksum(Hash, _File, Length);
	}

	auto CFile::fs_GetDirectoryChecksum
		(
			NStr::CStr const &_Path
			, NFunction::TCFunction<bool (NStr::CStr const &_File)> const &_fExcludeFile
			, NFunction::TCFunction<NCryptography::CHashDigest_MD5 (NStr::CStr const &_File)> const &_fGetHash
		)
		-> NCryptography::CHashDigest_MD5
	{
		NContainer::TCVector<NStr::CStr> Files = fs_FindFiles(_Path + "/*", EFileAttrib_File | EFileAttrib_Directory, true);
		NCryptography::CHash_MD5 Checksum;

		for (auto iFile = Files.f_GetIterator(); iFile; ++iFile)
		{
			if (_fExcludeFile(*iFile))
				continue;

			if (fs_FileExists(*iFile, EFileAttrib_File))
			{
				NCryptography::CHashDigest_MD5 FileHash;
				if (_fGetHash)
					FileHash = _fGetHash(*iFile);
				else
					FileHash = fs_GetFileChecksum(*iFile);

				Checksum.f_AddData(FileHash.f_GetData(), FileHash.mc_Size);
			}

			NStr::CStr FileName = CFile::fs_GetFile(*iFile);
			Checksum.f_AddData((uint8 *)FileName.f_GetStr(), FileName.f_GetLen());
		}

		return Checksum;
	}

	void CFile::fs_WriteStringToFile(NStr::CStr const &_Path, NStr::CStr const &_ToWrite, bool _bAddBOM, EFileAttrib _Attributes)
	{
		uint8 BOM[] = {0xEF, 0xBB, 0xBF};
		NStr::CStr UTF8 = _ToWrite;
		CFile File;
		File.f_Open(_Path, EFileOpen_Write | EFileOpen_ShareAll, _Attributes);
		if (_bAddBOM)
			File.f_Write(BOM, 3);
		File.f_Write(UTF8.f_GetStr(), UTF8.f_GetLen());
		File.f_Close();
	}

	NStr::CStr CFile::fs_ReadStringFromFile(NStr::CStr const &_Path, bool _bAssumeUTF8)
	{
		NStr::CStr FileData;
		TCBinaryStreamFile<> Stream;
		Stream.f_Open(_Path, EFileOpen_Read | EFileOpen_ShareAll);
		FileData = NStr::CStr::fs_ReadTextStream(Stream, _bAssumeUTF8);
		return FileData;
	}

	void CFile::fs_WriteStringToFile(NStr::CStrNonTracked const &_Path, NStr::CStrNonTracked const &_ToWrite, bool _bAddBOM, EFileAttrib _Attributes)
	{
		uint8 BOM[] = {0xEF, 0xBB, 0xBF};

		NStr::CStrNonTracked UTF8 = _ToWrite;

		CFile File;
		File.f_Open(_Path, EFileOpen_Write | EFileOpen_ShareAll | EFileOpen_NoLocalCache, _Attributes);
		if (_bAddBOM)
			File.f_Write(BOM, 3);
		File.f_Write(UTF8.f_GetStr(), UTF8.f_GetLen());
		File.f_Close();
	}

	NStr::CStrNonTracked CFile::fs_ReadStringFromFile(NStr::CStrNonTracked const &_Path, bool _bAssumeUTF8)
	{
		NStr::CStrNonTracked FileData;
		TCBinaryStreamFile<> Stream;
		Stream.f_Open(_Path, EFileOpen_Read | EFileOpen_ShareAll);
		FileData = NStr::CStrNonTracked::fs_ReadTextStream(Stream, _bAssumeUTF8);
		return FileData;
	}

	void CFile::fs_WriteStringToVector(NContainer::CByteVector &_File, NStr::CStr const &_ToWrite, bool _bAddBOM)
	{
		uint8 BOM[] = {0xEF, 0xBB, 0xBF};
		NStr::CStr UTF8 = _ToWrite;
		if (_bAddBOM)
			_File.f_Insert(BOM, 3);
		_File.f_Insert((uint8 const *)UTF8.f_GetStr(), UTF8.f_GetLen());
	}

	void CFile::fs_WriteFile(NStr::CStr const &_Path, NContainer::CByteVector const &_Data)
	{
		CFile File;
		File.f_Open(_Path, EFileOpen_Write | EFileOpen_ShareAll);
		File.f_Write(_Data.f_GetArray(), _Data.f_GetLen());
		File.f_Close();
	}

	NContainer::CByteVector CFile::fs_ReadFile(NStr::CStr const &_Path)
	{
		NContainer::CByteVector FileData;
		CFile File;
		File.f_Open(_Path, EFileOpen_Read | EFileOpen_ShareAll);
		FileData.f_SetLen(File.f_GetLength());
		File.f_Read(FileData.f_GetArray(), FileData.f_GetLen());
		return fg_Move(FileData);
	}

	void CFile::fs_WriteFileSecure(NStr::CStr const &_Path, NContainer::CSecureByteVector const &_Data)
	{
		CFile File;
		File.f_Open(_Path, EFileOpen_Write | EFileOpen_ShareAll | EFileOpen_NoLocalCache);
		File.f_Write(_Data.f_GetArray(), _Data.f_GetLen());
		File.f_Close();
	}

	NContainer::CSecureByteVector CFile::fs_ReadFileSecure(NStr::CStr const &_Path)
	{
		NContainer::CSecureByteVector FileData;
		CFile File;
		File.f_Open(_Path, EFileOpen_Read | EFileOpen_ShareAll | EFileOpen_NoLocalCache);
		FileData.f_SetLen(File.f_GetLength());
		File.f_Read(FileData.f_GetArray(), FileData.f_GetLen());
		return fg_Move(FileData);
	}

	umint CFile::fs_MaximumPathLength()
	{
		return NSys::NFile::fg_MaximumPathLength();
	}

	ch8 const *CFile::fs_GetInvalidFileNameChars(bool _bPath)
	{
		if (_bPath)
		{
			static ch8 const s_InvalidChars[] = {'<', '>', ':', '"', '\\', '|', '*', '?', 0};
			return s_InvalidChars;
		}
		else
		{
			static ch8 const s_InvalidChars[] = {'<', '>', ':', '"', '/', '\\', '|', '*', '?', 0};
			return s_InvalidChars;
		}
	}

	ch8 const **CFile::fs_GetInvalidFileNameNames()
	{
		static ch8 const *s_InvalidNames[] =
			{
				"CON"
				, "PRN"
				, "AUX"
				, "NUL"
				, "COM1"
				, "COM2"
				, "COM3"
				, "COM4"
				, "COM5"
				, "COM6"
				, "COM7"
				, "COM8"
				, "COM9"
				, "LPT1"
				, "LPT2"
				, "LPT3"
				, "LPT4"
				, "LPT5"
				, "LPT6"
				, "LPT7"
				, "LPT8"
				, "LPT9"
				, nullptr
			}
		;

		return s_InvalidNames;
	}

	NStr::CStr CFile::fs_MakeNiceFilename(NStr::CStr const &_CurrentName)
	{
		ch8 const *pInvalidFileNameChars = fs_GetInvalidFileNameChars(false);

		NStr::CUStr Output;
		Output = _CurrentName;
		NTraits::TCUnsigned<ch32> *pStr = (NTraits::TCUnsigned<ch32> *)Output.f_GetStrUniqueWritable();
		NTraits::TCUnsigned<ch8> const *pInvalidChars = (NTraits::TCUnsigned<ch8> const *)pInvalidFileNameChars;
		while (*pStr)
		{
			if (*pStr >= 1 && *pStr <= 31)
				*pStr = '_';
			else
			{
				NTraits::TCUnsigned<ch8> const *pInv = pInvalidChars;
				while (*pInv)
				{
					if (*pStr == *pInv)
					{
						*pStr = '_';
						break;
					}
					++pInv;
				}
			}

			++pStr;
		}

		ch8 const **pInvalidNames = fs_GetInvalidFileNameNames();

		pStr = (NTraits::TCUnsigned<ch32> *)Output.f_GetStrUniqueWritable();
		NStr::CUStr Output2;
		while (*pStr)
		{
			NTraits::TCUnsigned<ch32> const *pParseStart = pStr;

			while (*pStr && *pStr != '.' && *pStr != '/')
				++pStr;
			umint Len = pStr - pParseStart;
			bool bValid = true;
			if (Len)
			{
				ch8 const **pInv = pInvalidNames;
				while (*pInv)
				{
					if (NStr::fg_StrCmpNoCase(pParseStart, *pInv, Len) == 0)
						bValid = false;
					++pInv;
				}
			}

			if (bValid)
				Output2.f_AddStr(pParseStart, Len);
			else
			{
				Output2.f_AddStr(pParseStart, Len);
				Output2.f_AddChar('_');
			}

			if (*pStr)
			{
				Output2.f_AddChar(*pStr);
				++pStr;
			}
		}

		if (Output2.f_IsEmpty())
			Output2 = "_";
		else
		{
			ch32 LastChar = Output2[Output2.f_GetLen() - 1];
			if (LastChar == '.' || LastChar == ' ')
				Output2.f_AddChar('_');
		}

		Output = Output2;
		return Output;
	}

	auto CFile::fsp_EncodeChar(ch32 _Char) -> NStr::CFWStr16
	{
		if (_Char == '$')
			return str_utf16("$$");
		return NStr::CFWStr16::CFormat(str_utf16("${nfh}")) << _Char;
	}

	auto CFile::fsp_EncodeString(ch32 *_pChars, umint _Len) -> NStr::CUStr
	{
		NStr::CUStr Ret;

		for (umint iChar = 0; iChar < _Len; ++iChar)
			Ret += fsp_EncodeChar(_pChars[iChar]);

		return Ret;
	}

	NStr::CStr CFile::fs_MakeNiceUniqueFilename(NStr::CStr const &_CurrentName)
	{
		ch8 const *pInvalidFileNameChars = fs_GetInvalidFileNameChars(false);

		NStr::CUStr Input = _CurrentName;
		NStr::CUStr Output;
		NTraits::TCUnsigned<ch32> const *pStr = (NTraits::TCUnsigned<ch32> const *)Input.f_GetStr();
		NTraits::TCUnsigned<ch8> const *pInvalidChars = (NTraits::TCUnsigned<ch8> const *)pInvalidFileNameChars;
		while (*pStr)
		{
			if ((*pStr >= 1 && *pStr <= 31) || *pStr == '$')
				Output += fsp_EncodeChar(*pStr);
			else
			{
				bool bFound = false;
				NTraits::TCUnsigned<ch8> const *pInv = pInvalidChars;
				while (*pInv)
				{
					if (*pStr == *pInv)
					{
						Output += fsp_EncodeChar(*pStr);
						bFound = true;
						break;
					}
					++pInv;
				}
				if (!bFound)
					Output.f_AddChar(*pStr);
			}

			++pStr;
		}

		ch8 const **pInvalidNames = fs_GetInvalidFileNameNames();

		pStr = (NTraits::TCUnsigned<ch32> const *)Output.f_GetStr();
		NStr::CUStr Output2;
		while (*pStr)
		{
			NTraits::TCUnsigned<ch32> const *pParseStart = pStr;

			while (*pStr && *pStr != '.' && *pStr != '/')
				++pStr;
			umint Len = pStr - pParseStart;
			bool bValid = true;
			if (Len)
			{
				ch8 const **pInv = pInvalidNames;
				while (*pInv)
				{
					if (NStr::fg_StrCmpNoCase(pParseStart, *pInv, Len) == 0)
						bValid = false;
					++pInv;
				}
			}

			if (bValid)
				Output2.f_AddStr(pParseStart, Len);
			else
			{
				Output2.f_AddStr(pParseStart, Len);
				Output2.f_AddChar('$');
			}

			if (*pStr)
			{
				Output2.f_AddChar(*pStr);
				++pStr;
			}
		}

		if (Output2.f_IsEmpty())
			Output2 = "_";
		else
		{
			ch32 LastChar = Output2[Output2.f_GetLen() - 1];
			if (LastChar == '.' || LastChar == ' ')
				Output2.f_AddChar('_');
		}

		Output = Output2;

		return Output;
	}

	bool CFile::fs_IsValidFilePath(NStr::CStr const &_File, EInvalidPathReason &_InvalidReason, NStr::CStr &_InvalidPart)
	{
		_InvalidReason = EInvalidPathReason_Valid;
		ch8 const *pInvalidChars = fs_GetInvalidFileNameChars(true);

		NStr::CStr File = _File;

		if (File == "")
		{
			_InvalidReason = EInvalidPathReason_Empty;
			return false;
		}

		ch8 const *pParse = File;
		auto fParsePrefix = [&]
			{
				if (NStr::fg_CharIsAnsiAlphabetical(pParse[0]) && pParse[1] == ':')
					pParse += 2; // Windows drive
				else if ((NStr::fg_StrStartsWith(pParse, "//./") || NStr::fg_StrStartsWith(pParse, "//?/")) && NStr::fg_CharIsAnsiAlphabetical(pParse[4]) && pParse[5] == ':')
					pParse += 6; // Windows drive
			}
		;
		fParsePrefix();

		while (*pParse)
		{
			if (*pParse >= 1 && *pParse <= 31)
			{
				_InvalidReason = EInvalidPathReason_ControlCharacters;
				return false;
			}
			ch8 const *pInv = pInvalidChars;
			while (*pInv)
			{
				if (*pParse == *pInv)
				{
					ch8 Temp[2];
					Temp[0] = *pInv;
					Temp[1] = 0;
					_InvalidReason = EInvalidPathReason_SpecificCharacter;
					_InvalidPart = Temp;
					return false;
				}
				++pInv;
			}
			++pParse;
		}
		ch8 const **pInvalidNames = fs_GetInvalidFileNameNames();

		pParse = File;
		while (*pParse)
		{
			ch8 const *pParseStart = pParse;

			while (*pParse && *pParse != '.' && *pParse != '/')
				++pParse;
			umint Len = pParse - pParseStart;
			if (Len)
			{
				ch8 const **pInv = pInvalidNames;
				while (*pInv)
				{
					if (NStr::fg_StrLen(*pInv) == Len && NStr::fg_StrCmpNoCase(pParseStart, *pInv, Len) == 0)
					{
						_InvalidReason = EInvalidPathReason_SpecificWord;
						_InvalidPart = *pInv;
						return false;
					}
					++pInv;
				}
			}

			if (*pParse)
				++pParse;
		}

		pParse = File;
		fParsePrefix();

		// Parse away absolute starter
		while (*pParse == '/')
			++pParse;

		if (!*pParse)
		{
			_InvalidReason = EInvalidPathReason_EndWithSlash;
			return false;
		}

		while (*pParse)
		{
			ch8 const *pParseStart = pParse;

			while (*pParse && *pParse != '/')
				++pParse;

			umint Len = pParse - pParseStart;
			if (Len)
			{
				if (pParse[-1] == ' ')
				{
					_InvalidReason = EInvalidPathReason_EndWithSpace;
					return false;
				}

				if (pParse[-1] == '.')
				{
					_InvalidReason = EInvalidPathReason_EndWithDot;
					return false;
				}
			}
			else
			{
				_InvalidReason = EInvalidPathReason_Empty;
				return false;
			}

			if (*pParse)
				++pParse;
		}

		if (pParse[-1] == '/')
		{
			_InvalidReason = EInvalidPathReason_EndWithSlash;
			return false;
		}

		return true;
	}

	bool CFile::fs_IsValidFilePath(NStr::CStr const &_File, NStr::CStr &_Error)
	{
		EInvalidPathReason Reason;
		NStr::CStr InvalidPart;
		if (!fs_IsValidFilePath(_File, Reason, InvalidPart))
		{
			switch (Reason)
			{
			case EInvalidPathReason_Empty:
				{
					_Error = "be empty";
				}
				break;
			case EInvalidPathReason_ControlCharacters:
				{
					_Error = "contain characters between 1 and 31";
				}
				break;
			case EInvalidPathReason_SpecificCharacter:
				{
					_Error = NStr::CStr(NStr::CStr::CFormat("the character {}") << InvalidPart);
				}
				break;
			case EInvalidPathReason_SpecificWord:
				{
					_Error = NStr::CStr(NStr::CStr::CFormat("contain {} alone or with dots on both or either sides") << InvalidPart);
				}
				break;
			case EInvalidPathReason_EndWithSpace:
				{
					_Error = "end with a space";
				}
				break;
			case EInvalidPathReason_EndWithDot:
				{
					_Error = "end with a dot";
				}
				break;
			case EInvalidPathReason_EndWithSlash:
				{
					_Error = "end with a /";
				}
				break;
			default: DMibNeverGetHere; break;
			}
			return false;
		}
		return true;
	}

	bool CFile::fs_IsSafeRelativePath(NStr::CStr const &_String, NStr::CStr &o_Error)
	{
		if (fs_IsPathAbsolute(_String))
		{
			o_Error = "be absolute";
			return false;
		}

		if (fs_HasRelativeComponents(_String))
		{
			o_Error = "have relative path components '..' or '.'";
			return false;
		}

		if (_String.f_StartsWith("/")) // Root or similar
		{
			o_Error = "be root";
			return false;
		}
		if (_String.f_Find("//") >= 0) // Could mean special things
		{
			o_Error = "have //";
			return false;
		}

		if (_String.f_IsEmpty())
			return true;

		if (!fs_IsValidFilePath(_String, o_Error))
			return false;

		return true;
	}

	auto CFile::fs_RemoveIncompatible
		(
			EFileAttrib _SourceAttribs
			, NStr::CStr const &_Source
			, NStr::CStr const &_Destination
			, NFunction::TCFunction<EDiffCopyChangeAction (CFile::EDiffCopyChange _Change, NStr::CStr const &_Source, NStr::CStr const &_Destination, NStr::CStr const &_Link)>
			const &_fOnChange
		)
		-> bool
	{
		bool bChanged = false;
		auto Attribs = CFile::fs_GetAttributes(_Destination);
		if (_SourceAttribs & EFileAttrib_Link)
		{
			if (!(Attribs & EFileAttrib_Link))
			{
				if (Attribs & EFileAttrib_Directory)
				{
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

					if (_fOnChange)
						Action = _fOnChange(CFile::EDiffCopyChange_DirectoryDeleted, _Source, _Destination, NStr::CStr());

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						CFile::fs_DeleteDirectoryRecursive(_Destination, true);
					}
				}
				else
				{
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

					if (_fOnChange)
						Action = _fOnChange(CFile::EDiffCopyChange_FileDeleted, _Source, _Destination, NStr::CStr());

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						fg_DeleteFileRetryingUnprotected(_Destination);
					}
				}
			}
			else
			{
				NStr::CStr SourceLink = CFile::fs_ResolveSymbolicLink(_Source);
				NStr::CStr DestinationLink = CFile::fs_ResolveSymbolicLink(_Destination);
				if ((Attribs & EFileAttrib_Directory) != (_SourceAttribs & EFileAttrib_Directory) || SourceLink != DestinationLink)
				{
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

					if (_fOnChange)
						Action = _fOnChange(CFile::EDiffCopyChange_LinkDeleted, _Source, _Destination, NStr::CStr());

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						fg_DeleteFileRetryingUnprotected(_Destination);
					}
				}
			}
		}
		else
		{
			if (Attribs & EFileAttrib_Link)
			{
				EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

				if (_fOnChange)
					Action = _fOnChange(CFile::EDiffCopyChange_LinkDeleted, _Source, _Destination, NStr::CStr());

				if (Action == EDiffCopyChangeAction_Perform)
				{
					bChanged = true;
					fg_DeleteFileRetryingUnprotected(_Destination);
				}
			}
			else if ((Attribs & EFileAttrib_Directory) != (_SourceAttribs & EFileAttrib_Directory))
			{
				if (Attribs & EFileAttrib_Directory)
				{
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

					if (_fOnChange)
						Action = _fOnChange(CFile::EDiffCopyChange_DirectoryDeleted, _Source, _Destination, NStr::CStr());

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						CFile::fs_DeleteDirectoryRecursive(_Destination, true);
					}
				}
				else
				{
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

					if (_fOnChange)
						Action = _fOnChange(CFile::EDiffCopyChange_FileDeleted, _Source, _Destination, NStr::CStr());

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						fg_DeleteFileRetryingUnprotected(_Destination);
					}
				}
			}
		}

		return bChanged;
	}

	auto CFile::fsp_DiffCopyFileOrDirectory
		(
			NStr::CStr const &_Source
			, NStr::CStr const &_Destination
			, NFunction::TCFunction<EDiffCopyChangeAction (EDiffCopyChange _Change, NStr::CStr const &_Source, NStr::CStr const &_Destination, NStr::CStr const &_Link)> const &_fOnChange
			, NContainer::TCVector<NStr::CStr> const &_ExcludePatterns
		)
		-> bool
	{
		auto SourceAttribs = CFile::fs_GetAttributes(_Source);
		bool bIsDirectory = (SourceAttribs & EFileAttrib_Directory) != 0;
		bool bIsLink = (SourceAttribs & EFileAttrib_Link) != 0;
		bool bChanged = false;
		if (bIsDirectory && !bIsLink)
		{
			if (CFile::fs_FileExists(_Destination, EFileAttrib_File))
			{
				EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

				if (_fOnChange)
					Action = _fOnChange(EDiffCopyChange_FileDeleted, _Source, _Destination, NStr::CStr());

				if (Action == EDiffCopyChangeAction_Perform)
				{
					fg_DeleteFileRetryingUnprotected(_Destination);
					bChanged = true;
				}
			}
			CFile::fs_CreateDirectory(_Destination);

			auto fFindOptions = [&](NStr::CStr const &_Path, EFileAttrib _AttribMask)
				{
					CFindFilesOptions FindOptions(_Path, true);
					FindOptions.m_AttribMask = _AttribMask;
					FindOptions.m_ExcludePatterns = _ExcludePatterns;
					return FindOptions;
				}
			;

			NContainer::TCVector<CFile::CFoundFile> SourceFiles = CFile::fs_FindFiles(fFindOptions(_Source + "/*", EFileAttrib_File));
			NContainer::TCVector<CFile::CFoundFile> SourceDirectories = CFile::fs_FindFiles(fFindOptions(_Source + "/*", EFileAttrib_Directory));
			NContainer::TCVector<CFile::CFoundFile> ExistingFiles = CFile::fs_FindFiles(fFindOptions(_Destination + "/*", EFileAttrib_File));
			NContainer::TCVector<CFile::CFoundFile> ExistingDirectories = CFile::fs_FindFiles(fFindOptions(_Destination + "/*", EFileAttrib_Directory));

			NContainer::TCMap<NStr::CStr, CFile::CFoundFile> SourceFilesSet;
			for (auto iFile = SourceFiles.f_GetIterator(); iFile; ++iFile)
			{
				NStr::CStr Key = iFile->m_Path.f_Extract(_Source.f_GetLen() + 1);
				SourceFilesSet[Key] = *iFile;
			}
			NContainer::TCMap<NStr::CStr, CFile::CFoundFile> SourceDirectoriesSet;
			for (auto iFile = SourceDirectories.f_GetIterator(); iFile; ++iFile)
			{
				NStr::CStr Key = iFile->m_Path.f_Extract(_Source.f_GetLen() + 1);
				SourceDirectoriesSet[Key] = *iFile;
			}

			for (auto iFile = ExistingFiles.f_GetIterator(); iFile; ++iFile)
			{
				NStr::CStr File = iFile->m_Path.f_Extract(_Destination.f_GetLen() + 1);
				if (!SourceFilesSet.f_FindEqual(File))
				{
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;
					if (_fOnChange)
						Action = _fOnChange(EDiffCopyChange_FileDeleted, NStr::CStr(), iFile->m_Path, NStr::CStr());

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						fg_DeleteFileRetryingUnprotected(iFile->m_Path);
					}
				}
			}

			for (auto iFile = ExistingDirectories.f_GetIterator(); iFile; ++iFile)
			{
				NStr::CStr File = iFile->m_Path.f_Extract(_Destination.f_GetLen() + 1);
				if (!SourceDirectoriesSet.f_FindEqual(File))
				{
					if (CFile::fs_FileExists(iFile->m_Path, EFileAttrib_Directory))
					{
						EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

						if (_fOnChange)
							Action = _fOnChange(EDiffCopyChange_DirectoryDeleted, NStr::CStr(), iFile->m_Path, NStr::CStr());

						if (Action == EDiffCopyChangeAction_Perform)
						{
							bChanged = true;
							CFile::fs_DeleteDirectoryRecursive(iFile->m_Path, true);
						}
					}
				}
			}

			for (auto iFile = SourceDirectoriesSet.f_GetIterator(); iFile; ++iFile)
			{
				NStr::CStr Dest = CFile::fs_AppendPath(_Destination, iFile.f_GetKey());
				CFile::fs_CreateDirectory(CFile::fs_GetPath(Dest));
				if (CFile::fs_FileExists(Dest))
				{
					if (CFile::fs_RemoveIncompatible(iFile->m_Attribs, iFile->m_Path, Dest, _fOnChange))
						bChanged = true;
				}

				if (iFile->m_Attribs & EFileAttrib_Link)
				{
					if (!CFile::fs_FileExists(Dest))
					{
						NStr::CStr Link = CFile::fs_ResolveSymbolicLink(iFile->m_Path);
						EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

						if (_fOnChange)
							Action = _fOnChange(EDiffCopyChange_LinkCreated, iFile->m_Path, Dest, Link);

						if (Action == EDiffCopyChangeAction_Perform)
						{
							bChanged = true;
							CFile::fs_CreateSymbolicLink(Link, Dest, (iFile->m_Attribs & (EFileAttrib_Directory | EFileAttrib_File)), ESymbolicLinkFlag_Relative);
						}
					}
				}
				else
				{
					if (!CFile::fs_FileExists(Dest, EFileAttrib_Directory))
					{
						EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

						if (_fOnChange)
							Action = _fOnChange(EDiffCopyChange_DirectoryCreated, iFile->m_Path, Dest, NStr::CStr());

						if (Action == EDiffCopyChangeAction_Perform)
						{
							bChanged = true;
							CFile::fs_CreateDirectory(Dest);
						}
					}
				}
			}

			for (auto iFile = SourceFilesSet.f_GetIterator(); iFile; ++iFile)
			{
				NStr::CStr Dest = CFile::fs_AppendPath(_Destination, iFile.f_GetKey());
				CFile::fs_CreateDirectory(CFile::fs_GetPath(Dest));
				if (CFile::fs_FileExists(Dest))
				{
					if (CFile::fs_RemoveIncompatible(iFile->m_Attribs, iFile->m_Path, Dest, _fOnChange))
						bChanged = true;
				}

				if (iFile->m_Attribs & EFileAttrib_Link)
				{
					if (!CFile::fs_FileExists(Dest))
					{
						NStr::CStr Link = CFile::fs_ResolveSymbolicLink(iFile->m_Path);
						EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

						if (_fOnChange)
							Action = _fOnChange(EDiffCopyChange_LinkCreated, iFile->m_Path, Dest, Link);

						if (Action == EDiffCopyChangeAction_Perform)
						{
							bChanged = true;
							CFile::fs_CreateSymbolicLink(Link, Dest, (iFile->m_Attribs & (EFileAttrib_Directory | EFileAttrib_File)), ESymbolicLinkFlag_Relative);
						}
					}
				}
				else
				{
					if (CFile::fsp_CopyFileDiff(iFile->m_Path, Dest, true, _fOnChange, true))
						bChanged = true;
				}
			}
		}
		else
		{
			// Remove old files
			if (CFile::fs_FileExists(_Destination))
			{
				if (CFile::fs_RemoveIncompatible(SourceAttribs, _Source, _Destination, _fOnChange))
					bChanged = true;
			}

			CFile::fs_CreateDirectory(CFile::fs_GetPath(_Destination));
			if (SourceAttribs & EFileAttrib_Link)
			{
				if (!CFile::fs_FileExists(_Destination))
				{
					NStr::CStr Link = CFile::fs_ResolveSymbolicLink(_Source);
					EDiffCopyChangeAction Action = EDiffCopyChangeAction_Perform;

					if (_fOnChange)
						Action = _fOnChange(EDiffCopyChange_LinkCreated, _Source, _Destination, Link);

					if (Action == EDiffCopyChangeAction_Perform)
					{
						bChanged = true;
						CFile::fs_CreateSymbolicLink(Link, _Destination, (SourceAttribs & (EFileAttrib_Directory | EFileAttrib_File)), ESymbolicLinkFlag_Relative);
					}
				}
			}
			else
			{
				if (CFile::fsp_CopyFileDiff(_Source, _Destination, true, _fOnChange, true))
					bChanged = true;
			}
		}

		return bChanged;
	}

	auto CFile::fs_DiffCopyFileOrDirectory
		(
			NStr::CStr const &_Source
			, NStr::CStr const &_Destination
			, NFunction::TCFunction<EDiffCopyChangeAction (EDiffCopyChange _Change, NStr::CStr const &_Source, NStr::CStr const &_Destination, NStr::CStr const &_Link)> const &_fOnChange
			, NContainer::TCVector<NStr::CStr> const &_ExcludePatterns
			, fp32 _Timeout
		)
		-> bool
	{
		NTime::CStopwatch Stopwatch;
		Stopwatch.f_Start();
		while (1)
		{
			try
			{
				return fsp_DiffCopyFileOrDirectory(_Source, _Destination, _fOnChange, _ExcludePatterns);
			}
			catch (CExceptionFile const &)
			{
				if (Stopwatch.f_GetTime() >= _Timeout)
					throw;
				NSys::fg_Thread_Sleep(NMisc::fg_GetRandomFloat() * 0.100);
			}
		}
	}

	CLockFile::CLockFile()
	{
	}

	CLockFile::CLockFile(NStr::CStr const &_FilePath, NFile::EFileOpen _LockFlags)
	{
		f_SetLockFile(_FilePath, _LockFlags);
	}

	CLockFile::~CLockFile()
	{
		f_Unlock();
	}

	void CLockFile::f_SetLockFile(NStr::CStr const &_FilePath, NFile::EFileOpen _LockFlags)
	{
		f_Unlock();
		mp_FilePath = _FilePath;
		mp_LockFlags = _LockFlags;
	}

	NStr::CStr CLockFile::f_GetLockFile() const
	{
		return mp_FilePath;
	}

	void CLockFile::f_LockWithException(fp64 _TimeoutSeconds)
	{
		using namespace NStr;

		CStr LastError;
		ELockResult LockResult = f_Lock(_TimeoutSeconds, &LastError);

		switch (LockResult)
		{
		case ELockResult_Locked: break;
		case ELockResult_TimedOut: DMibError("Timed out waiting for lock: {}"_f << LastError);
		case ELockResult_NoAccess: DMibError("Could not acquire the file lock. {}"_f << LastError);
		case ELockResult_DoesNotExist: DMibError("Could not acquire the file lock. {}"_f << LastError);
		default: DMibError("Unknown error");
		}
	}

	// Retry only lock or sharing conflicts. A negative timeout waits indefinitely, zero tries once, and a positive
	// timeout is checked after each conflict. The last sleep can extend past the timeout.
	// Return DoesNotExist if the rights check cannot find the parent directory or a file the flags require to exist.
	// On POSIX this includes ENAMETOOLONG, even when the file exists.
	// Other failures to check access or open the file return NoAccess. An empty lock path throws.
	// Each failed attempt sets o_pError if supplied. Success leaves it unchanged, even after a retry.
	CLockFile::ELockResult CLockFile::f_Lock(fp64 _TimeoutSeconds, NStr::CStr *o_pError)
	{
		if (mp_FilePath.f_IsEmpty())
			DMibErrorFile("No lock file specified!");

		bool bMayCreate = (mp_LockFlags & EFileOpen_Write) && !(mp_LockFlags & (EFileOpen_DontCreate | EFileOpen_Directory));

		// The local cache queries the file size after the lock is acquired. Avoid that extra point of failure but keep
		// the cache's implicit read access. A write-only open can block on a FIFO and cannot take a shared NFSv4 lock.
		EFileOpen OpenFlags = mp_LockFlags | EFileOpen_NoLocalCache;
		if ((mp_LockFlags & EFileOpen_Write) && !(mp_LockFlags & (EFileOpen_Directory | EFileOpen_NoLocalCache)))
			OpenFlags |= EFileOpen_Read;

		auto fRightsResult = [&](ELockResult _Result) -> ELockResult
			{
				if (o_pError)
					*o_pError = _Result == ELockResult_NoAccess ? "Cannot access the lock file or its parent directory" : "Could not resolve the lock file path or its parent directory";

				return _Result;
			}
		;

		try
		{
			EFileRight RightsToCheck = EFileRight_None;

			if (OpenFlags & EFileOpen_Read)
				RightsToCheck |= EFileRight_Read;

			if (OpenFlags & EFileOpen_Write)
				RightsToCheck |= EFileRight_Write;

			ECheckFileRights RightResult = CFile::fs_CheckFileRights(mp_FilePath, RightsToCheck);
			if (RightResult == ECheckFileRights_NoAccess)
				return fRightsResult(ELockResult_NoAccess);
			else if (RightResult == ECheckFileRights_DoesNotExist)
			{
				if (!bMayCreate)
					return fRightsResult(ELockResult_DoesNotExist);

#ifdef DPlatformFamily_Windows
				// Windows normally grants the privilege to bypass directory traversal checks.
				EFileRight DirectoryRights = EFileRight_Write;
#else
				// A process can create files with write and search permission even if it cannot list the directory.
				EFileRight DirectoryRights = EFileRight_Write | EFileRight_Execute;
#endif
				NStr::CStr Directory = CFile::fs_GetPath(mp_FilePath);

				if (Directory.f_IsEmpty())
					Directory = ".";

				RightResult = CFile::fs_CheckFileRights(Directory, DirectoryRights);
				if (RightResult == ECheckFileRights_NoAccess)
					return fRightsResult(ELockResult_NoAccess);
				else if (RightResult == ECheckFileRights_DoesNotExist)
					return fRightsResult(ELockResult_DoesNotExist);
			}
		}
		catch (NException::CException const &_Exception)
		{
			if (o_pError)
				*o_pError = _Exception.f_GetErrorStr();

			return ELockResult_NoAccess;
		}

		NTime::CStopwatch Timer(true);

		while (1)
		{
			try
			{
				mp_LockFile.f_Open(mp_FilePath, OpenFlags);
				break;
			}
			catch (CExceptionFileLocked const &_Exception)
			{
				if (o_pError)
					*o_pError = _Exception.f_GetErrorStr();
			}
			catch (NException::CException const &_Exception)
			{
				if (o_pError)
					*o_pError = _Exception.f_GetErrorStr();

				// The file may have disappeared while we waited. Both checks follow native symbolic links.
				// On Windows they check the file that stores a Malterlib emulated link's target path.
				if (!bMayCreate)
				{
					bool bExists = true;

					try
					{
						bExists = CFile::fs_CheckFileRights(mp_FilePath, EFileRight_None) != ECheckFileRights_DoesNotExist;
					}
					catch (NException::CException const &)
					{
					}

					if (!bExists)
						return ELockResult_DoesNotExist;
				}

				return ELockResult_NoAccess;
			}

			if (_TimeoutSeconds < 0.0)
			{
			}
			else if (_TimeoutSeconds == 0.0)
				break;
			else if (Timer.f_GetTime() < _TimeoutSeconds)
			{
			}
			else
				break;

			NSys::fg_Thread_Sleep(fp64(0.1) + fp64(0.5) * NMisc::fg_GetRandomFloat());
		}

		return mp_LockFile.f_IsValid() ? ELockResult_Locked : ELockResult_TimedOut;
	}

	void CLockFile::f_Unlock()
	{
		if (mp_LockFile.f_IsValid())
			mp_LockFile.f_Close();
	}

	bool CLockFile::f_HasLock() const // Do I have the lock?
	{
		return mp_LockFile.f_IsValid();
	}

	CFileChangeNotification::CFileChangeNotification()
	{
		mp_pNotification = nullptr;
	}

	CFileChangeNotification::~CFileChangeNotification()
	{
		if (NException::fg_UncaughtExceptions())
		{
			try
			{
				f_Close();
			}
			catch (NException::CException const &)
			{
			}
			return;
		}
		f_Close();
	}

	void CFileChangeNotification::f_Close()
	{
		if (mp_pNotification)
		{
			NSys::NFile::fg_ChangeNotification_Close(mp_pNotification);
			mp_pNotification = nullptr;
		}
	}

	void CFileChangeNotification::f_Open(NStr::CStr const &_Path, EFileChange _OpenFlags, NMib::NThread::CSemaphoreAggregate *_pReportTo)
	{
		f_Close();
		mp_pNotification = NSys::NFile::fg_ChangeNotification_Open(_Path, _OpenFlags, _pReportTo);
	}

	bool CFileChangeNotification::f_IsOpen()
	{
		return mp_pNotification != nullptr;
	}

	bool CFileChangeNotification::f_Changed()
	{
		return NSys::NFile::fg_ChangeNotification_Changed(mp_pNotification);
	}

	bool CFileChangeNotification::f_GetNotification(CNotification &_ToFill)
	{
		if (!f_IsOpen())
			DMibErrorFile("Notification not open");
		if (NSys::NFile::fg_ChangeNotification_GetNotification(mp_pNotification, _ToFill.m_Path, _ToFill.m_Notification, _ToFill.m_PathFrom))
			return true;
		return false;
	}

	bool CFileChangeNotification::fs_Supported()
	{
		return NSys::NFile::fg_ChangeNotification_Supported();
	}

	aint CFileChangeNotifier::f_Main()
	{
		while (true)
		{
			if (mp_Notification.f_IsOpen())
			{
				NMib::NFile::CFileChangeNotification::CNotification Notification;
				while (mp_Notification.f_GetNotification(Notification))
					mp_fNotify(Notification);
			}
			if (f_GetState() == NThread::EThreadState_EventWantQuit)
				break;
			m_EventWantQuit.f_Wait();
		}
		return 0;
	}

	NMib::NStr::CStr CFileChangeNotifier::f_GetThreadName()
	{
		return "CFileChangeNotifier";
	}

	CFileChangeNotifier::CFileChangeNotifier
		(
			NMib::NStr::CStr const &_Path
			, NMib::NFile::EFileChange _OpenFlags
			, NFunction::TCFunction<void (CFileChangeNotification::CNotification const &_Change)> const &_fNotify
		)
		: mp_fNotify(_fNotify)
	{
		mp_Notification.f_Open(_Path, _OpenFlags, &m_EventWantQuit);
		f_Start();
	}

	CFileChangeNotifier::~CFileChangeNotifier()
	{
		f_Stop();
	}

	NEncoding::CEJsonSorted CFile::fs_AttribToJson(EFileAttrib _Attribs)
	{
		NEncoding::CEJsonSorted Json;
		auto &OutArray = Json.f_Array();

		if (_Attribs & EFileAttrib_Directory)
			OutArray.f_Insert("Directory");
		if (_Attribs & EFileAttrib_Link)
			OutArray.f_Insert("Link");
		if (_Attribs & EFileAttrib_Hidden)
			OutArray.f_Insert("Hidden");
		if (_Attribs & EFileAttrib_ReadOnly)
			OutArray.f_Insert("ReadOnly");
		if (_Attribs & EFileAttrib_System)
			OutArray.f_Insert("System");
		if (_Attribs & EFileAttrib_File)
			OutArray.f_Insert("File");
		if (_Attribs & EFileAttrib_BackedUp)
			OutArray.f_Insert("BackedUp");
		if (_Attribs & EFileAttrib_Archive)
			OutArray.f_Insert("Archive");
		if (_Attribs & EFileAttrib_Executable)
			OutArray.f_Insert("Executable");
		if (_Attribs & EFileAttrib_EmulatedLink)
			OutArray.f_Insert("EmulatedLink");
		if (_Attribs & EFileAttrib_UserExecute)
			OutArray.f_Insert("UserExecute");
		if (_Attribs & EFileAttrib_UserRead)
			OutArray.f_Insert("UserRead");
		if (_Attribs & EFileAttrib_UserWrite)
			OutArray.f_Insert("UserWrite");
		if (_Attribs & EFileAttrib_GroupExecute)
			OutArray.f_Insert("GroupExecute");
		if (_Attribs & EFileAttrib_GroupRead)
			OutArray.f_Insert("GroupRead");
		if (_Attribs & EFileAttrib_GroupWrite)
			OutArray.f_Insert("GroupWrite");
		if (_Attribs & EFileAttrib_EveryoneExecute)
			OutArray.f_Insert("EveryoneExecute");
		if (_Attribs & EFileAttrib_EveryoneRead)
			OutArray.f_Insert("EveryoneRead");
		if (_Attribs & EFileAttrib_EveryoneWrite)
			OutArray.f_Insert("EveryoneWrite");
		if (_Attribs & EFileAttrib_UnixAttributesValid)
			OutArray.f_Insert("UnixAttributesValid");

		return Json;
	}

	EFileAttrib CFile::fs_AttribFromJson(NEncoding::CEJsonSorted const &_Json)
	{
		EFileAttrib Attribs = EFileAttrib_None;

		for (auto &Attrib : _Json.f_Array())
		{
			NStr::CStr AttribStr = Attrib.f_String();

			if (AttribStr == "Directory")
				Attribs |= EFileAttrib_Directory;
			else if (AttribStr == "Link")
				Attribs |= EFileAttrib_Link;
			else if (AttribStr == "Hidden")
				Attribs |= EFileAttrib_Hidden;
			else if (AttribStr == "ReadOnly")
				Attribs |= EFileAttrib_ReadOnly;
			else if (AttribStr == "System")
				Attribs |= EFileAttrib_System;
			else if (AttribStr == "File")
				Attribs |= EFileAttrib_File;
			else if (AttribStr == "BackedUp")
				Attribs |= EFileAttrib_BackedUp;
			else if (AttribStr == "Archive")
				Attribs |= EFileAttrib_Archive;
			else if (AttribStr == "Executable")
				Attribs |= EFileAttrib_Executable;
			else if (AttribStr == "EmulatedLink")
				Attribs |= EFileAttrib_EmulatedLink;
			else if (AttribStr == "UserExecute")
				Attribs |= EFileAttrib_UserExecute;
			else if (AttribStr == "UserRead")
				Attribs |= EFileAttrib_UserRead;
			else if (AttribStr == "UserWrite")
				Attribs |= EFileAttrib_UserWrite;
			else if (AttribStr == "GroupExecute")
				Attribs |= EFileAttrib_GroupExecute;
			else if (AttribStr == "GroupRead")
				Attribs |= EFileAttrib_GroupRead;
			else if (AttribStr == "GroupWrite")
				Attribs |= EFileAttrib_GroupWrite;
			else if (AttribStr == "EveryoneExecute")
				Attribs |= EFileAttrib_EveryoneExecute;
			else if (AttribStr == "EveryoneRead")
				Attribs |= EFileAttrib_EveryoneRead;
			else if (AttribStr == "EveryoneWrite")
				Attribs |= EFileAttrib_EveryoneWrite;
			else if (AttribStr == "UnixAttributesValid")
				Attribs |= EFileAttrib_UnixAttributesValid;
		}

		return Attribs;
	}

	CFileIoTempBuffer::CFileIoTempBuffer() = default;
	CFileIoTempBuffer::~CFileIoTempBuffer() = default;

	inline_never void CFileIoTempBuffer::fp_CreateBuffer()
	{
		mp_Data.f_SetLen(gc_IdealIoSize);
	}

	CFileIoTempBufferSecure::CFileIoTempBufferSecure() = default;

	CFileIoTempBufferSecure::~CFileIoTempBufferSecure()
	{
		if (this->mp_nUsedBytes && !this->mp_Data.f_IsEmpty())
			NMemory::fg_SecureMemClear(this->mp_Data.f_GetArray(), this->mp_nUsedBytes);
	}
}
