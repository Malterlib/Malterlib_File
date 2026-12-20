// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_File_ExeFS.h"

namespace NAOCC
{
	umint g_nExeFSBytes = 0;
	uint8 const *g_pExeFSBytes = nullptr;

	void fg_SetExeFSData(int _nBytes, DMibKeepsArgument void const *_pData)
	{
		g_nExeFSBytes = _nBytes;
		g_pExeFSBytes = (uint8 const *)_pData;
	}
}

namespace NMib::NFile
{
	CExeFS::~CExeFS()
	{
		// Close in correct order
		m_FileSystem.f_Close();
		m_SubStream.f_Close();
		m_ExeFile.f_Close();
	}

	bool fg_OpenExeFS(CExeFS &_FS)
	{
		// Try new style first.
		if (NAOCC::g_nExeFSBytes && NAOCC::g_pExeFSBytes)
		{
			try
			{
				_FS.m_InProcStream.f_OpenRead(NAOCC::g_pExeFSBytes, NAOCC::g_nExeFSBytes);
				_FS.m_FileSystem.f_Open(&_FS.m_InProcStream);
				return true;
			}
			catch (NException::CException)
			{
				return false;
			}
		}

#if defined(DCompiler_GCC)
		unsigned long long nDataBytes;
		void *pData = NMib::NSys::fg_GetExeData("HS", "ExeFs", nDataBytes);

		if (!pData)
			return false;

		try
		{
			_FS.m_InProcStream.f_OpenRead(pData, nDataBytes);
			_FS.m_FileSystem.f_Open(&_FS.m_InProcStream);
			return true;
		}
		catch (NException::CException)
		{
		}
		return false;

#elif defined(DPlatformFamily_Windows)
		try
		{
			NStr::CStr FileName = NFile::CFile::fs_GetModulePath(NMisc::fg_FunctionPtrToVoidPtr(&fg_ReadExeFSFile));

			_FS.m_ExeFile.f_Open(FileName, EFileOpen_Read | EFileOpen_ShareAll);
			int32 ClusterSize = 1024;

			int32 nClustersToSearch = 1024;
			CMibFilePos FileSize = fg_AlignDown(_FS.m_ExeFile.f_GetLength() - (sizeof(int64) + 8), ClusterSize);

			ch8 const *pSigOrig = "SFEXESDI";
			ch8 Temp[9];
			for (umint iChar = 0; iChar < 8; ++iChar)
				Temp[iChar] = pSigOrig[7 - iChar];
			Temp[8] = 0;
			ch8 const *pSig = Temp;

			umint const SigSize = 8;
			ch8 Signature[SigSize + 1];
			Signature[SigSize] = 0;

			while (nClustersToSearch && FileSize > 0)
			{
				--nClustersToSearch;
				_FS.m_ExeFile.f_SetPosition(FileSize);

				int64 MalterlibFsFilePos = 0;

				_FS.m_ExeFile.f_ConsumeBytes(Signature, SigSize);

				if (NStr::fg_StrCmp(Signature, pSig) == 0)
				{
					// We have an existing file system
					_FS.m_ExeFile >> MalterlibFsFilePos;
					_FS.m_SubStream.f_Open(&_FS.m_ExeFile, MalterlibFsFilePos, FileSize - MalterlibFsFilePos);
					_FS.m_FileSystem.f_Open(&_FS.m_SubStream);

					return true;
				}
				else
					FileSize -= ClusterSize;
			}
		}
		catch (NException::CException)
		{
		}
		return false;
#endif
		return false;
	}

	bool fg_ReadExeFSFile(NStr::CStr const &_FileName, NContainer::CByteVector &_ReadTo)
	{
		CExeFS ExeFs;

		if (!fg_OpenExeFS(ExeFs))
			return false;

		if (!ExeFs.m_FileSystem.f_FileExists(_FileName))
			return false;
		return ExeFs.m_FileSystem.f_ReadFileToMemory(_FileName, _ReadTo);
	}
}
