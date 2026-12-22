// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Test/Exception>
#include <Mib/File/VirtualFS>
#include <Mib/Thread/Thread>
#include <Mib/Core/OnScopeExitCatch>

using namespace NMib::NContainer;
using namespace NMib::NStr;
using namespace NMib::NFile;
using namespace NMib;
#ifdef DPlatformFamily_Windows
#	include "stdlib.h"
#	include <Mib/Core/PlatformSpecific/WindowsFilePath>
#else
#	include <sys/stat.h>
#	include <fcntl.h>
#	include <stdlib.h>
#	include <unistd.h>
#	include <signal.h>
#	include <sys/resource.h>
#endif
#if defined(DPlatformFamily_macOS) || defined(DPlatformFamily_Linux)
#	include <sys/xattr.h>
#endif

namespace
{
	// Cleanup removes the entire directory, so reject a name already in use.
	CStr fg_CreateOwnTestDirectory(ch8 const *_pName)
	{
		CStr Directory = CFile::fs_GetProgramDirectory() / CStr("{}-{nfh}"_f << _pName << NMisc::fg_GetRandomUnsigned());
		if (CFile::fs_FileExists(Directory))
			DMibError("Cannot reuse existing test directory '{}'"_f << Directory);

		CFile::fs_CreateDirectory(Directory);
		fg_TestAddCleanupPath(Directory);

		return Directory;
	}

	struct CFile_Tests : public NMib::NTest::CTest
	{
		struct CProgress : public CFileProgress
		{
			CProgress();

			void f_Progress(CMibFilePos _Position, CMibFilePos _TotalSize);

			bool m_bCalled;
		};

		struct CCommonPathResult
		{
			auto operator <=> (CCommonPathResult const &_Other) const noexcept = default;

			template <typename tf_CStr>
			void f_Format(tf_CStr &o_String) const;

			CStr m_Common;
			CStr m_Path0;
			CStr m_Path1;
		};

		static CStr fs_GetFullPath(ch8 const *_pPath, ch8 const *_pBase);

		static CStr fs_GetExpandedPath(ch8 const *_pPath, bool _bAddCurrentDir = true);

		static bool fs_IsPathAbsolute(ch8 const *_pPath);

		static CStr fs_MakePathRelative(ch8 const *_pAbsolutePath, ch8 const *_pAbsoluteBase);

		static CStr fs_GetPath(ch8 const *_pFile);

		static CStr fs_GetMalterlibPath(ch8 const *_pFile);

		static CStr fs_AppendPath(ch8 const *_pPath, ch8 const *_pAppend);

		static CStr fs_RemovePathTopLevels(ch8 const *_pPath, umint _Levels);

		static CStr fs_GetFile(ch8 const *_pFile);

		static CStr fs_GetExtension(ch8 const *_pFile);

		static CStr fs_GetDrive(ch8 const *_pFile);

		static CStr fs_GetFileNoExt(ch8 const *_pFile);

		static CStr fs_GetCommonPath(ch8 const *_pPath0, ch8 const *_pPath1);

		static CCommonPathResult fs_GetCommonPathAndMakeRelative(ch8 const *_pPath0, ch8 const *_pPath1);

		void f_DoTests();
	};

	CFile_Tests::CProgress::CProgress()
		: m_bCalled(false)
	{
	}

	void CFile_Tests::CProgress::f_Progress(CMibFilePos _Position, CMibFilePos _TotalSize)
	{
		m_bCalled = true;
	}

	template <typename tf_CStr>
	void CFile_Tests::CCommonPathResult::f_Format(tf_CStr &o_String) const
	{
		o_String += typename tf_CStr::CFormat("Path0: {} Path1: {} Common: {}") << m_Path0 << m_Path1 << m_Common;
	}

	CStr CFile_Tests::fs_GetFullPath(ch8 const *_pPath, ch8 const *_pBase)
	{
		return CFile::fs_GetFullPath(CStr(_pPath), CStr(_pBase));
	}

	CStr CFile_Tests::fs_GetExpandedPath(ch8 const *_pPath, bool _bAddCurrentDir)
	{
		return CFile::fs_GetExpandedPath(CStr(_pPath), _bAddCurrentDir);
	}

	bool CFile_Tests::fs_IsPathAbsolute(ch8 const *_pPath)
	{
		return CFile::fs_IsPathAbsolute(CStr(_pPath));
	}

	CStr CFile_Tests::fs_MakePathRelative(ch8 const *_pAbsolutePath, ch8 const *_pAbsoluteBase)
	{
		return CFile::fs_MakePathRelative(CStr(_pAbsolutePath), CStr(_pAbsoluteBase));
	}

	CStr CFile_Tests::fs_GetPath(ch8 const *_pFile)
	{
		return CFile::fs_GetPath(CStr(_pFile));
	}

	CStr CFile_Tests::fs_GetMalterlibPath(ch8 const *_pFile)
	{
		return CFile::fs_GetMalterlibPath(CStr(_pFile));
	}

	CStr CFile_Tests::fs_AppendPath(ch8 const *_pPath, ch8 const *_pAppend)
	{
		return CFile::fs_AppendPath(CStr(_pPath), CStr(_pAppend));
	}

	CStr CFile_Tests::fs_RemovePathTopLevels(ch8 const *_pPath, umint _Levels)
	{
		return CFile::fs_RemovePathTopLevels(CStr(_pPath), _Levels);
	}

	CStr CFile_Tests::fs_GetFile(ch8 const *_pFile)
	{
		return CFile::fs_GetFile(CStr(_pFile));
	}

	CStr CFile_Tests::fs_GetExtension(ch8 const *_pFile)
	{
		return CFile::fs_GetExtension(CStr(_pFile));
	}

	CStr CFile_Tests::fs_GetDrive(ch8 const *_pFile)
	{
		return CFile::fs_GetDrive(CStr(_pFile));
	}

	CStr CFile_Tests::fs_GetFileNoExt(ch8 const *_pFile)
	{
		return CFile::fs_GetDrive(CStr(_pFile));
	}

	CStr CFile_Tests::fs_GetCommonPath(ch8 const *_pPath0, ch8 const *_pPath1)
	{
		return CFile::fs_GetCommonPath(CStr(_pPath0), CStr(_pPath1));
	}

	CFile_Tests::CCommonPathResult CFile_Tests::fs_GetCommonPathAndMakeRelative(ch8 const *_pPath0, ch8 const *_pPath1)
	{
		CStr Path0 = _pPath0;
		CStr Path1 = _pPath1;
		CStr Common = CFile::fs_GetCommonPathAndMakeRelative(Path0, Path1);

		return CCommonPathResult
			{
				.m_Common = fg_Move(Common)
				, .m_Path0 = fg_Move(Path0)
				, .m_Path1 = fg_Move(Path1)
			}
		;
	}

	void CFile_Tests::f_DoTests()
	{
		DMibTestSuite("Valid path")
		{
			CStr Error;
			DMibTest(!DMibExpr(CFile::fs_IsValidFilePath("com1", Error)));
			DMibTest(!DMibExpr(CFile::fs_IsValidFilePath("CoM1", Error)));
			DMibTest(!DMibExpr(CFile::fs_IsValidFilePath("COM1", Error)));
			DMibTest(!DMibExpr(CFile::fs_IsValidFilePath("COM2", Error)));
			DMibTest(DMibExpr(CFile::fs_IsValidFilePath("COM", Error)));
			DMibTest(DMibExpr(CFile::fs_IsValidFilePath("com.malterlib", Error)));
			DMibTest(DMibExpr(CFile::fs_IsValidFilePath("malterlib.com", Error)));
			DMibTest(DMibExpr(CFile::fs_IsValidFilePath("C:/malterlib.com", Error)));
			DMibTest(DMibExpr(CFile::fs_IsValidFilePath("//./b:/malterlib.com/malterlib.com", Error)));
			DMibTest(DMibExpr(CFile::fs_IsValidFilePath("//?/a:/malterlib.com/malterlib.com", Error)));
		};
		DMibTestSuite("Nice filename")
		{
			CStr FileName = CFile::fs_MakeNiceUniqueFilename("com");
			FileName = CFile::fs_MakeNiceUniqueFilename("com");
			FileName = CFile::fs_MakeNiceUniqueFilename(".com.");
			FileName = CFile::fs_MakeNiceFilename("com");
			FileName = CFile::fs_MakeNiceFilename("com");
			FileName = CFile::fs_MakeNiceFilename(".com.");
		};
		DMibTestSuite("Default paths")
		{
			DMibTest(DMibExpr(CFile::fs_GetProgramPath()) == DMibExpr(CFile::fs_GetProgramPathNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetProgramDirectory()) == DMibExpr(CFile::fs_GetProgramDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetCurrentDirectory()) == DMibExpr(CFile::fs_GetCurrentDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetUserProgramDirectory()) == DMibExpr(CFile::fs_GetUserProgramDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetUserLocalProgramDirectory()) == DMibExpr(CFile::fs_GetUserLocalProgramDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetUserLocalProgramCacheDirectory()) == DMibExpr(CFile::fs_GetUserLocalProgramCacheDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetTemporaryDirectory()) == DMibExpr(CFile::fs_GetTemporaryDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetRawTemporaryDirectory()) == DMibExpr(CFile::fs_GetRawTemporaryDirectoryNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetModulePath((void *)&CFile_Tests::fs_GetFileNoExt)) == DMibExpr(CFile::fs_GetModulePathNonTracked((void *)&CFile_Tests::fs_GetFileNoExt)));
			DMibTest(DMibExpr(CFile::fs_GetProgramRoot()) == DMibExpr(CFile::fs_GetProgramRootNonTracked()));
			DMibTest(DMibExpr(CFile::fs_GetUserHomeDirectory()) == DMibExpr(CFile::fs_GetUserHomeDirectoryNonTracked()));

			DMibTest(DMibExpr(CFile::fs_GetModulePath((void *)&CFile_Tests::fs_GetFileNoExt)) == DMibExpr(CFile::fs_GetProgramPath()));
		};
		DMibTestSuite("Path utils")
		{
			CStr CurrentDir = CFile::fs_GetCurrentDirectory();
			CStr CurrentDrive = CFile::fs_GetDrive(CurrentDir);

			DMibTest(DMibExpr(fs_GetDrive("./Test")) == DMibExpr(""));
			DMibTest(DMibExpr(fs_GetDrive("//Test")) == DMibExpr("//Test"));
			DMibTest(DMibExpr(fs_GetDrive("//Test/")) == DMibExpr("//Test"));
			DMibTest(DMibExpr(fs_GetDrive("//Test/Testing")) == DMibExpr("//Test"));
			DMibTest(DMibExpr(fs_GetDrive("//Test/Testing/Testing")) == DMibExpr("//Test"));
			DMibTest(DMibExpr(fs_GetDrive("D:/")) == DMibExpr("D:"));
			DMibTest(DMibExpr(fs_GetDrive("D:")) == DMibExpr("D:"));
			DMibTest(DMibExpr(fs_GetDrive("D")) == DMibExpr(""));
			DMibTest(DMibExpr(fs_GetDrive("")) == DMibExpr(""));

			DMibTest(DMibExpr(fs_GetExpandedPath("/Test")) == DMibExpr(CurrentDrive + "/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("/Test/Test1")) == DMibExpr(CurrentDrive + "/Test/Test1"));
			DMibTest(DMibExpr(fs_GetExpandedPath("../Test")) == DMibExpr(CFile::fs_GetExpandedPath(CurrentDir + "/../Test")));
			DMibTest(DMibExpr(fs_GetExpandedPath("./Test")) == DMibExpr(CurrentDir + "/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("D:/./Test")) == DMibExpr("D:/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("D:/../Test")) == DMibExpr("D:/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("D:/Testing1/../Test")) == DMibExpr("D:/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("D:/Testing1/Testing2/../Test")) == DMibExpr("D:/Testing1/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("//Testing/./Test")) == DMibExpr("//Testing/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("//Testing/../Test")) == DMibExpr("//Testing/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("//Testing/Testing1/../Test")) == DMibExpr("//Testing/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("//Testing/Testing1/Testing2/../Test")) == DMibExpr("//Testing/Testing1/Test"));
			DMibTest(DMibExpr(fs_GetExpandedPath("//Testing/Testing1/Testing2/")) == DMibExpr("//Testing/Testing1/Testing2"));
			DMibTest(DMibExpr(fs_GetExpandedPath("//Testing/Testing1//Testing2/")) == DMibExpr("//Testing/Testing1/Testing2"));
			{
				DMibTestPath("Expand repeated separators");
				DMibExpect(CFile::fs_GetExpandedPath(CStr("secrets//../Key.pem"), CStr("/Base")), ==, "/Base/Key.pem");
				DMibExpect(CFile::fs_GetExpandedPath(CStr("a//b"), CStr("/Base")), ==, "/Base/a/b");
				DMibExpect(fs_GetExpandedPath("/Fred//../Wilma"), ==, CurrentDrive + "/Wilma");
				DMibExpect(fs_GetExpandedPath("//Testing/Testing1//../Test"), ==, "//Testing/Test");
			}

			DMibTest(DMibExpr(CFile::fs_CondensePath("/Fred/Wilma")) == DMibExpr("/Fred/Wilma"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("Fred/Wilma")) == DMibExpr("Fred/Wilma"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("/Fred/Wilma/")) == DMibExpr("/Fred/Wilma/"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("/Fred/Wilma/../Barney/BamBam")) == DMibExpr("/Fred/Barney/BamBam"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("/Fred/..")) == DMibExpr("/"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("/")) == DMibExpr("/"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("/Fred/Wilma/../Barney/../BamBam")) == DMibExpr("/Fred/BamBam"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("/Fred/Wilma/../Barney/../BamBam/")) == DMibExpr("/Fred/BamBam/"));
			DMibTest
				(
					DMibExpr(CFile::fs_CondensePath("Projects/Malterlib/Library/Core/Proj/MSVC/../../../GUI/Malterlib_GUI.h")) == DMibExpr("Projects/Malterlib/Library/GUI/Malterlib_GUI.h")
				)
			;
			{
				DMibTestPath("Condense keeps spaces");
				DMibExpect(CFile::fs_CondensePath("dir/ Spaced.txt"), ==, "dir/ Spaced.txt");
				DMibExpect(CFile::fs_CondensePath("a /b"), ==, "a /b");
				DMibExpect(CFile::fs_CondensePath("a/ /b"), ==, "a/ /b");
				DMibExpect(CFile::fs_CondensePath("a/  "), ==, "a/  ");
				DMibExpect(CFile::fs_CondensePath("a/b /.."), ==, "a");
				DMibExpect(CFile::fs_CondensePath("a/ /../b"), ==, "a/b");
				DMibExpect(CFile::fs_CondensePath("a/ ./b/ ../c"), ==, "a/ ./b/ ../c");
				DMibExpect(CFile::fs_CondensePath("a/./ b/."), ==, "a/ b");
				DMibExpect(CFile::fs_CondensePath("/ x/"), ==, "/ x/");
				DMibExpect(CFile::fs_CondensePath("/ x/../ y /"), ==, "/ y /");
				DMibExpect(CFile::fs_CondensePath("C:/ x/../ y"), ==, "C:/ y");
				DMibExpect(CFile::fs_CondensePath("a// b//"), ==, "a/ b/");
#ifdef DPlatformFamily_Windows
				DMibExpect(CFile::fs_CondensePath("//server/share/ a/.."), ==, "//server/share/");
				DMibExpect(CFile::fs_CondensePath("//server/ share /x/.."), ==, "//server/ share /");
#else
				DMibExpect(CFile::fs_CondensePath("//server/share/ a/.."), ==, "/server/share");
#endif
			}
			{
				DMibTestPath("Condense keeps .. it can't apply");
				DMibExpect(CFile::fs_CondensePath(".."), ==, "..");
				DMibExpect(CFile::fs_CondensePath("../.."), ==, "../..");
				DMibExpect(CFile::fs_CondensePath("a/../.."), ==, "..");
				DMibExpect(CFile::fs_CondensePath("a/../../b"), ==, "../b");
				DMibExpect(CFile::fs_CondensePath("../a/../b"), ==, "../b");
				DMibExpect(CFile::fs_CondensePath("a/.."), ==, "");
			}
			{
				DMibTestPath("Condense stops .. at the root");
				DMibExpect(CFile::fs_CondensePath("/.."), ==, "/");
				DMibExpect(CFile::fs_CondensePath("/a/../.."), ==, "/");
				DMibExpect(CFile::fs_CondensePath("/../a"), ==, "/a");
				DMibExpect(CFile::fs_CondensePath("/../a/../../b/"), ==, "/b/");
				DMibExpect(CFile::fs_CondensePath("/a/../"), ==, "/");
#ifdef DPlatformFamily_Windows
				DMibExpect(CFile::fs_CondensePath("C:/../a"), ==, "C:/a");
				DMibExpect(CFile::fs_CondensePath("C:/a/../.."), ==, "C:/");
				DMibExpect(CFile::fs_CondensePath("//server/share/.."), ==, "//server/share/");
				DMibExpect(CFile::fs_CondensePath("//server/share/../other"), ==, "//server/share/other");
				DMibExpect(CFile::fs_CondensePath("//server/share/a/../../b"), ==, "//server/share/b");
				DMibExpect(CFile::fs_CondensePath("//?/UNC/server/share/../other"), ==, "//?/UNC/server/share/other");
				DMibExpect(CFile::fs_CondensePath("//server/share"), ==, "//server/share");
				DMibExpect(CFile::fs_CondensePath("//server//share/x"), ==, "//server/share/x");
				DMibExpect(CFile::fs_CondensePath("//server///share//x/.."), ==, "//server/share/");
				DMibExpect(CFile::fs_CondensePath("//?/UNC/server//share/x"), ==, "//?/UNC/server/share/x");
				DMibExpect(CFile::fs_CondensePath("//server//share"), ==, "//server/share");
				DMibExpect(CFile::fs_CondensePath("//server/./share/x"), ==, "//server/share/x");
				DMibExpect(CFile::fs_CondensePath("//server/.//./share/./x"), ==, "//server/share/x");
				DMibExpect(CFile::fs_CondensePath("//?/UNC/server/./share"), ==, "//?/UNC/server/share");
				DMibExpect(CFile::fs_CondensePath("//server/../share/x"), ==, "//server/share/x");
				DMibExpect(CFile::fs_CondensePath("//server/..//./../share"), ==, "//server/share");
				DMibExpect(CFile::fs_CondensePath("//server/..share/x"), ==, "//server/..share/x");
#endif
			}
#ifdef DPlatformFamily_Windows
			DMibTest(DMibExpr(CFile::fs_CondensePath("C:/Fred/Wilma/../Barney/../BamBam/")) == DMibExpr("C:/Fred/BamBam/"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("C:/Fred/Wilma")) == DMibExpr("C:/Fred/Wilma"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("C:\\Fred\\Wilma")) == DMibExpr("C:/Fred/Wilma"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("//?/C:/Fred/Wilma")) == DMibExpr("//?/C:/Fred/Wilma"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("//?/UNC/MyComp/Fred\\Wilma")) == DMibExpr("//?/UNC/MyComp/Fred/Wilma"));
			DMibTest(DMibExpr(CFile::fs_CondensePath("//MyComp/Fred\\Wilma")) == DMibExpr("//MyComp/Fred/Wilma"));

#endif

			DMibTest(DMibExpr(fs_MakePathRelative("/Fred/Wilma/BamBam.txt", "/Fred/Barney")) == DMibExpr("../Wilma/BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("/Fred/Wilma/Betty/BamBam.txt", "/Fred")) == DMibExpr("Wilma/Betty/BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("/Fred/BamBam.txt", "/Fred/Wilma/Betty")) == DMibExpr("../../BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("/Fred/BamBam.txt", "/Fred")) == DMibExpr("BamBam.txt"));
#ifdef DPlatformFamily_Windows
			DMibTest(DMibExpr(fs_MakePathRelative("C:/Fred/Wilma/BamBam.txt", "C:/Fred/Barney")) == DMibExpr("../Wilma/BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("//?/C:/Fred/Wilma/BamBam.txt", "//?/C:/Fred/Barney")) == DMibExpr("../Wilma/BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("//?/C:/Fred/Wilma/BamBam.txt", "C:/Fred/Barney")) == DMibExpr("../Wilma/BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("//?/UNC/MyComp/Fred/Wilma/BamBam.txt", "//?/UNC/MyComp/Fred/Barney")) == DMibExpr("../Wilma/BamBam.txt"));
			DMibTest(DMibExpr(fs_MakePathRelative("//MyComp/Fred/Wilma/BamBam.txt", "//MyComp/Fred/Barney")) == DMibExpr("../Wilma/BamBam.txt"));
			// A UNC share is a root, so .. cannot reach another share.
			DMibExpect(fs_MakePathRelative("//MyComp/Other/BamBam.txt", "//MyComp/Fred/Barney"), ==, "//MyComp/Other/BamBam.txt");
			DMibExpect(fs_MakePathRelative("//?/UNC/MyComp/Other/BamBam.txt", "//?/UNC/MyComp/Fred"), ==, "//?/UNC/MyComp/Other/BamBam.txt");
			DMibExpect(fs_MakePathRelative("//MyComp/Fred/BamBam.txt", "//MyComp/Fred"), ==, "BamBam.txt");
			DMibExpect(fs_MakePathRelative("//?/UNC/MyComp/Fred/BamBam.txt", "//MyComp/Fred/"), ==, "BamBam.txt");
			DMibExpect(fs_MakePathRelative("//MyComp//Fred/BamBam.txt", "//MyComp/Fred"), ==, "BamBam.txt");
			DMibExpect(fs_MakePathRelative("//MyComp/./Fred/BamBam.txt", "//MyComp/Fred/"), ==, "BamBam.txt");
			DMibExpect(fs_MakePathRelative("//MyComp/../Fred/BamBam.txt", "//?/UNC/MyComp/Fred"), ==, "BamBam.txt");
			DMibExpect(fs_MakePathRelative("//?/UNC/MyComp//Fred/Wilma/BamBam.txt", "//MyComp/Fred/Barney"), ==, "../Wilma/BamBam.txt");
#endif

			DMibExpect(fs_GetCommonPath("/Fred/Wilma/BamBam.txt", "/Fred/Barney"), ==, "/Fred");
			DMibExpect(fs_GetCommonPath("/Fred/Barney", "/Fred/Wilma/BamBam.txt"), ==, "/Fred");
			DMibExpect(fs_GetCommonPath("/Fred/Wilma/BamBam.txt", "/Fred/Barney/"), ==, "/Fred");
			DMibExpect(fs_GetCommonPath("/Fred/Barney/", "/Fred/Wilma/BamBam.txt"), ==, "/Fred");
			DMibExpect(fs_GetCommonPath("/Fred/Barney\\", "/Fred\\Wilma/BamBam.txt"), ==, "/Fred");

			DMibExpect(fs_GetCommonPath("/Fred/Wilma/BamBam.txt", "/Fred/Wilma"), ==, "/Fred/Wilma");
			DMibExpect(fs_GetCommonPath("/Fred/Wilma", "/Fred/Wilma/BamBam.txt"), ==, "/Fred/Wilma");
			DMibExpect(fs_GetCommonPath("/Fred/Wilma/BamBam.txt", "/Fred/Wilma/"), ==, "/Fred/Wilma");
			DMibExpect(fs_GetCommonPath("/Fred/Wilma/", "/Fred/Wilma/BamBam.txt"), ==, "/Fred/Wilma");
			DMibExpect(fs_GetCommonPath("/Fred\\Wilma/", "/Fred/Wilma\\BamBam.txt"), ==, "/Fred\\Wilma");

			DMibExpect(fs_GetCommonPath("/Fred/Wilma/BamBam.txt", "/Fred/Wilma/BamBam.txt"), ==, "/Fred/Wilma/BamBam.txt");
			DMibExpect(fs_GetCommonPath("/Fred\\Wilma/BamBam.txt", "/Fred/Wilma\\BamBam.txt"), ==, "/Fred\\Wilma/BamBam.txt");

			DMibExpect(fs_GetCommonPath("/Wilma/Wilma/BamBam.txt", "/Fred/Wilma/BamBam.txt"), ==, "");
			DMibExpect(fs_GetCommonPath("/Wilma\\Wilma/BamBam.txt", "/Fred/Wilma\\BamBam.txt"), ==, "");

			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Fred/Wilma/BamBam.txt", "/Fred/Barney")
					, ==
					, (CCommonPathResult{.m_Common = "/Fred", .m_Path0 = "Wilma/BamBam.txt", .m_Path1 = "Barney"})
				)
			;
			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Fred/Barney", "/Fred/Wilma/BamBam.txt")
					, ==
					, (CCommonPathResult{.m_Common = "/Fred", .m_Path0 = "Barney", .m_Path1 = "Wilma/BamBam.txt"})
				)
			;
			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Fred/Wilma/BamBam.txt", "/Fred/Barney/")
					, ==
					, (CCommonPathResult{.m_Common = "/Fred", .m_Path0 = "Wilma/BamBam.txt", .m_Path1 = "Barney/"})
				)
			;
			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Fred/Barney/", "/Fred/Wilma/BamBam.txt")
					, ==
					, (CCommonPathResult{.m_Common = "/Fred", .m_Path0 = "Barney/", .m_Path1 = "Wilma/BamBam.txt"})
				)
			;
			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("\\Fred/Barney/", "/Fred/Wilma\\BamBam.txt")
					, ==
					, (CCommonPathResult{.m_Common = "\\Fred", .m_Path0 = "Barney/", .m_Path1 = "Wilma\\BamBam.txt"})
				)
			;
			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Fred/Barney/", "\\Fred/Wilma\\BamBam.txt")
					, ==
					, (CCommonPathResult{.m_Common = "/Fred", .m_Path0 = "Barney/", .m_Path1 = "Wilma\\BamBam.txt"})
				)
			;

			DMibExpect(fs_GetCommonPathAndMakeRelative("/Fred/Wilma/BamBam.txt", "/Fred/Wilma"), ==, (CCommonPathResult{.m_Common = "/Fred/Wilma", .m_Path0 = "BamBam.txt", .m_Path1 = ""}));
			DMibExpect(fs_GetCommonPathAndMakeRelative("/Fred/Wilma", "/Fred/Wilma/BamBam.txt"), ==, (CCommonPathResult{.m_Common = "/Fred/Wilma", .m_Path0 = "", .m_Path1 = "BamBam.txt"}));
			DMibExpect(fs_GetCommonPathAndMakeRelative("/Fred/Wilma/BamBam.txt", "/Fred/Wilma/"), ==, (CCommonPathResult{.m_Common = "/Fred/Wilma", .m_Path0 = "BamBam.txt", .m_Path1 = ""}));
			DMibExpect(fs_GetCommonPathAndMakeRelative("/Fred/Wilma/", "/Fred/Wilma/BamBam.txt"), ==, (CCommonPathResult{.m_Common = "/Fred/Wilma", .m_Path0 = "", .m_Path1 = "BamBam.txt"}));

			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Fred/Wilma/BamBam.txt", "/Fred/Wilma/BamBam.txt")
					, ==
					, (CCommonPathResult{.m_Common = "/Fred/Wilma/BamBam.txt", .m_Path0 = "", .m_Path1 = ""})
				)
			;

			DMibExpect
				(
					fs_GetCommonPathAndMakeRelative("/Wilma/Wilma/BamBam.txt", "/Fred/Wilma/BamBam.txt")
					, ==
					, (CCommonPathResult{.m_Common = "", .m_Path0 = "/Wilma/Wilma/BamBam.txt", .m_Path1 = "/Fred/Wilma/BamBam.txt"})
				)
			;
		};

#ifdef DPlatformFamily_Windows
		DMibTestSuite("Windows paths")
		{
			CStr CurrentDir = CFile::fs_GetCurrentDirectory();
			CStr CurrentDrive = CFile::fs_GetDrive(CFile::fs_GetCurrentDirectory());

			if (CurrentDrive[1] == ':')
			{
				DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("/Test", true, -1))) == DMibExpr("\\\\?\\" + CurrentDrive.f_ReplaceChar('/', '\\') + "\\Test"));
				DMibTest
					(
						DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("/Test/Test1", true, -1)))
						== DMibExpr("\\\\?\\" + CurrentDrive.f_ReplaceChar('/', '\\') + "\\Test\\Test1")
					)
				;
				DMibTest
					(
						DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("../Test", true, -1)))
						== DMibExpr("\\\\?\\" + CFile::fs_GetExpandedPath(CurrentDir + "/../Test").f_ReplaceChar('/', '\\'))
					)
				;
				DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("./Test", true, -1))) == DMibExpr("\\\\?\\" + CurrentDir.f_ReplaceChar('/', '\\') + "\\Test"));
			}
			else
			{
				CurrentDrive = CurrentDrive.f_Extract(2);
				DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("/Test", true, -1))) == DMibExpr("\\\\?\\UNC\\" + CurrentDrive.f_ReplaceChar('/', '\\') + "\\Test"));
				DMibTest
					(
						DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("/Test/Test1", true, -1)))
						== DMibExpr("\\\\?\\UNC\\" + CurrentDrive.f_ReplaceChar('/', '\\') + "\\Test\\Test1")
					)
				;
				DMibTest
					(
						DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("../Test", true, -1)))
						== DMibExpr("\\\\?\\UNC\\" + CFile::fs_GetExpandedPath(CurrentDir + "/../Test").f_Extract(2).f_ReplaceChar('/', '\\'))
					)
				;
				DMibTest
					(
						DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("./Test", true, -1)))
						== DMibExpr("\\\\?\\UNC\\" + CurrentDir.f_Extract(2).f_ReplaceChar('/', '\\') + "\\Test")
					)
				;
			}
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/", true, -1))) == DMibExpr("\\\\?\\D:\\"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:", true, -1))) == DMibExpr("\\\\?\\D:\\"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/Testing1/..", true, _MAX_PATH))) == DMibExpr("D:\\"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//?/D:/", true, -1))) == DMibExpr("\\\\?\\d:\\"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertFromWindowsPath(CStr("\\\\?\\D:\\")))) == DMibExpr("d:"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertFromWindowsPath(CStr("D:\\")))) == DMibExpr("d:"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertFromWindowsPath(NStr::CWStr(CStr("D:\\"))))) == DMibExpr("d:"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertFromWindowsPath(CStr("D:x")))) == DMibExpr("d:x"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/./Test", true, -1))) == DMibExpr("\\\\?\\D:\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/../Test", true, -1))) == DMibExpr("\\\\?\\D:\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/Testing1/../Test", true, -1))) == DMibExpr("\\\\?\\D:\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/Testing1/Testing2/../Test", true, -1))) == DMibExpr("\\\\?\\D:\\Testing1\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/./Test", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/../Test", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/Testing1/../Test", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/Testing1/Testing2/../Test", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Testing1\\Test"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/Testing1/Testing2/", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Testing1\\Testing2"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/Testing1//Testing2/", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Testing1\\Testing2"));

			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//?/UNC/Testing/Testing1/Testing2/", true, -1))) == DMibExpr("\\\\?\\UNC\\Testing\\Testing1\\Testing2"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//?/D:/Testing1", true, -1))) == DMibExpr("\\\\?\\d:\\Testing1"));

			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//?/UNC/Testing/Testing1/Testing2", true, _MAX_PATH))) == DMibExpr("\\\\Testing\\Testing1\\Testing2"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//?/D:/Testing1", true, _MAX_PATH))) == DMibExpr("d:\\Testing1"));

			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("//Testing/Testing1/Testing2", true, _MAX_PATH))) == DMibExpr("\\\\Testing\\Testing1\\Testing2"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertToWindowsPath("D:/Testing1", true, _MAX_PATH))) == DMibExpr("D:\\Testing1"));

			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertFromWindowsPath(CStr("\\\\?\\UNC\\Testing\\Testing1\\Testing2")))) == DMibExpr("//Testing/Testing1/Testing2"));
			DMibTest(DMibExpr(NStr::CStr(NFile::NPlatform::fg_ConvertFromWindowsPath(CStr("\\\\?\\D:\\Testing1")))) == DMibExpr("d:/Testing1"));
		};

		DMibTestSuite("Windows long paths")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestWindowsLongPath";
			if (CFile::fs_FileExists(RootPath + "/FileTest", EFileAttrib_Directory))
				CFile::fs_DeleteDirectoryRecursive(RootPath + "/FileTest", true);
			CStr TestPath = RootPath + "/FileTest/";
			while (TestPath.f_GetLen() < 1024)
			{
				if (CFile::fs_GetFile(TestPath).f_GetLen() > 1)
					TestPath += "/";
				TestPath += "A";
				CStr ExceptionMessage;
				try
				{
					CFile::fs_CreateDirectory(CFile::fs_GetPath(TestPath));
					{
						CFile File;
						if (TestPath.f_GetLen() == 260)
							int BreakpointAnchor = 0;
						File.f_Open(TestPath, EFileOpen_Write);
						File.f_SetAttributes(EFileAttrib_Executable);
					}
					CFile::fs_DeleteFile(TestPath);
				}
				catch (NMib::NException::CException const &_Exception)
				{
					ExceptionMessage = _Exception.f_GetErrorStr();
				}
				DMibTest(DMibExpr(ExceptionMessage) == DMibExpr(""))(ETestFlag_Aggregated);
			}

			CFile::fs_DeleteDirectoryRecursive(RootPath + "/FileTest");
		};
#endif
		DMibTestSuite("Tests")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestMain";
			fg_TestAddCleanupPath(RootPath);

			for (umint iVariant = 0; iVariant < 8; ++iVariant)
			{
				CStr TestName = "File functions";
				bool bLongNames = iVariant & 1;
				if (bLongNames)
					TestName = "File functions long names";
				bool bRecursive = iVariant & 2;
				bool bSymlinkDir = iVariant & 4;

				if (bRecursive)
					TestName += " recursive notifications";
				else
					TestName += " non recursive notifications";

				if (bSymlinkDir)
					TestName += " in symlinked dir";

				{
					DMibTestPath(TestName);
					CStr CurrentDir = RootPath;
					if (CFile::fs_FileExists(CurrentDir, EFileAttrib_Directory))
						CFile::fs_DeleteDirectoryRecursive(CurrentDir, true);

					if (bSymlinkDir)
					{
						CFile::fs_CreateDirectory(CurrentDir / "LinkTarget");
						CFile::fs_CreateSymbolicLink(CurrentDir / "LinkTarget", CurrentDir / "SymlinkDir", EFileAttrib_Directory, ESymbolicLinkFlag_None);
						CurrentDir = CurrentDir / "SymlinkDir/Dir";
					}

					CStr TestFileName;
					CStr FirstTestFileDir;
					if (bLongNames)
					{
						CStr SubDir = "/TestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTestTest";
						TestFileName = CurrentDir;
						FirstTestFileDir = CurrentDir + SubDir;
						for (umint iDepth = 0; iDepth < 32; ++iDepth)
						{
							if (umint(TestFileName.f_GetLen() + SubDir.f_GetLen()) > (CFile::fs_MaximumPathLength() - 32u))
								break;

							TestFileName += SubDir;
						}
						TestFileName += "/Testfile.txt";
					}
					else
						TestFileName = CurrentDir + "/Testfile.txt";

					CStr TestFileName2 = CFile::fs_GetPath(TestFileName) + "/Testfile2.txt";
					CStr TestFileName3 = CFile::fs_GetPath(TestFileName) + "/Testfile3.txt";

					CStr TestFileDir = CFile::fs_GetPath(TestFileName);

					if (CFile::fs_FileExists(TestFileName))
					{
						CFile::fs_DeleteFile(TestFileName);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName)))(NMib::NTest::ETest_FailAndStop);
					}
					if (!CFile::fs_FileExists(TestFileDir, EFileAttrib_Directory))
					{
						CFile::fs_CreateDirectory(TestFileDir);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileDir, EFileAttrib_Directory)))(NMib::NTest::ETest_FailAndStop);
					}
					if (NMib::NFile::CFileChangeNotification::fs_Supported())
					{
						{
							CFile::fs_CreateDirectory(TestFileDir + "/TestDir");
						}

						CFileChangeNotification FileChangeNotification;
#ifdef DPlatformFamily_macOS
						if (!bLongNames)
							FileChangeNotification.f_Open(TestFileDir.f_UpperCase(), EFileChange_Recursive | EFileChange_Write | EFileChange_FileName, nullptr);
						else
#endif
							FileChangeNotification.f_Open(TestFileDir, EFileChange_Recursive | EFileChange_Write | EFileChange_FileName, nullptr);
						FileChangeNotification.f_Close();

						CStr NotificationDir = !bLongNames ? TestFileDir : FirstTestFileDir;
						FileChangeNotification.f_Open(NotificationDir, EFileChange_Recursive | EFileChange_Write | EFileChange_FileName, nullptr);

						CFileChangeNotification FileChangeNotificationNonRecursive;
						FileChangeNotificationNonRecursive.f_Open(NotificationDir, EFileChange_Write | EFileChange_FileName, nullptr);

						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Write | EFileOpen_ShareAll);
							File.f_Write("Testing", 7);
							DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_File)) == DMibExpr(EFileAttrib_File));
							File.f_SetAttributes(EFileAttrib_ReadOnly);
							DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable)) == DMibExpr(EFileAttrib_ReadOnly));
							File.f_SetAttributes(EFileAttrib_Executable);
							DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable)) == DMibExpr(EFileAttrib_Executable));
							File.f_SetAttributes(EFileAttrib_Executable | EFileAttrib_ReadOnly);
							DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable)) == DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable));
							File.f_SetAttributes(EFileAttrib_None);
							DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable)) == DMibExpr(EFileAttrib_None));
							File.f_Close();
						}
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Read | EFileOpen_ShareAll);
							ch8 Temp[8];
							NMib::NMemory::fg_MemClear(Temp);
							File.f_Read(Temp, 7);
							File.f_Close();
							DMibTest(DMibExpr(fg_StrCmp(Temp, "Testing") == 0));
						}

						{
							CFileChangeNotification FileChangeNotificationFile;
							DMibTest
								(
									DMibExpr(TCThrowsException<NMib::NFile::CExceptionFile>())
									== DMibLExpr(FileChangeNotificationFile.f_Open(TestFileName, EFileChange_Write | EFileChange_FileName, nullptr);)
								)
							;
						}

						int32 MaxTries = 10000;
						bool bFoundNotification = false;
						bool bFiredNonRecursive = false;
						bool bFoundAnyNotification = false;
						while (--MaxTries)
						{
							CFileChangeNotification::CNotification Notification;
							if (FileChangeNotification.f_GetNotification(Notification))
							{
								bFoundAnyNotification = true;
								if (NotificationDir + "/" + Notification.m_Path == TestFileName)
									bFoundNotification = true;
							}

							if (FileChangeNotificationNonRecursive.f_GetNotification(Notification))
								bFiredNonRecursive = true;

							if (bFoundNotification && (bLongNames || bFiredNonRecursive))
								break;

							NMib::NSys::fg_Thread_Sleep(0.001f);
						}
						DMibExpectTrue(bFoundAnyNotification);
						DMibExpectTrue(bFoundNotification);
						if (!bLongNames)
							DMibExpectTrue(bFiredNonRecursive);
						else
							DMibExpectFalse(bFiredNonRecursive);
						FileChangeNotification.f_Close();
						FileChangeNotificationNonRecursive.f_Close();

						CFile::fs_DeleteDirectory(TestFileDir + "/TestDir");

						DMibExpect(MaxTries, >, 0);

						TCVector<CStr> Files = CFile::fs_FindFiles(CFile::fs_GetPath(TestFileName) + "/*", EFileAttrib_File, true);

						DMibExpect(Files.f_Contains(TestFileName), >=, 0);
					}

					bool bPollMacOS = false;
#ifdef DPlatformFamily_macOS
					bPollMacOS = true;
					// bPollMacOS = CSystem::ms_PlatformVersion < 10'07'00;
#endif

					if (NMib::NFile::CFileChangeNotification::fs_Supported())
					{
						CStr TestDir = TestFileDir + "/TestDir2";
						if (CFile::fs_FileExists(TestDir))
							CFile::fs_DeleteDirectoryRecursive(TestDir);
						if (CFile::fs_FileExists(CFile::fs_GetPath(TestDir) + "/SubDir2"))
							CFile::fs_DeleteDirectoryRecursive(CFile::fs_GetPath(TestDir) + "/SubDir2");
						CFile::fs_CreateDirectory(TestDir);
#ifdef DPlatformFamily_macOS
						if (CSystem::ms_PlatformVersion < 10'13'00)
							NSys::fg_Thread_Sleep(1.5); // Wait for old notifications to be unqueued
#endif

						auto fSleep = [&]
							{
								if (CSystem::ms_PlatformVersion < 10'13'00)
								{
									if (bPollMacOS)
										NSys::fg_Thread_Sleep(1.5f);
								}
#ifdef DPlatformFamily_Windows
								NSys::fg_Thread_Sleep(0.01f);
#endif
							}
						;

						fSleep();

						NMib::NThread::CEventAutoReset Event;
						CFileChangeNotification FileChangeNotification;
						FileChangeNotification.f_Open(TestDir, bRecursive ? EFileChange_All : EFileChange_All & ~EFileChange_Recursive, &Event);

						bool bEnableLogs = (fg_TestReportFlags() & ETestReportFlag_EnableLogs) != 0;

						auto fTrace = [&](CStr const &_Change, CFileChangeNotification::CNotification const &_Notification)
							{
								if (!bEnableLogs)
									return;

								CStr NotName;
								switch (_Notification.m_Notification)
								{
								case EFileChangeNotification_Undefined: NotName = "Undefined"; break;
								case EFileChangeNotification_Unknown: NotName = "Unknown"; break;
								case EFileChangeNotification_Added: NotName = "Added"; break;
								case EFileChangeNotification_Removed: NotName = "Removed"; break;
								case EFileChangeNotification_Modified: NotName = "Modified"; break;
								case EFileChangeNotification_Renamed: NotName = "Renamed"; break;
								}

								DMibConErrOut("{}: {}: {} -> {}\n", _Change, NotName, _Notification.m_Path, _Notification.m_PathFrom);
							}
						;
						auto fWaitForChange = [&](CStr const &_Desc) -> CFileChangeNotification::CNotification
							{
								CFileChangeNotification::CNotification Notification;
								while (!FileChangeNotification.f_GetNotification(Notification))
									DMibExpectFalse(Event.f_WaitTimeout(10.0))(ETest_FailAndStop)(ETestFlag_Aggregated);

								fTrace(_Desc, Notification);

								return Notification;
							}
						;
						auto fTryWaitForChange = [&](CStr const &_Desc, CFileChangeNotification::CNotification &o_Notification)
							{
								while (!FileChangeNotification.f_GetNotification(o_Notification))
								{
									if (Event.f_WaitTimeout(2.0))
										return false;
								}

								fTrace(_Desc, o_Notification);

								return true;
							}
						;
						auto fHasChange = [&]() -> bool
							{
								CFileChangeNotification::CNotification Notification;
								bool bHasChange = false;
								while (FileChangeNotification.f_GetNotification(Notification))
								{
									fTrace("Extra change", Notification);
									bHasChange = true;
								}
								return bHasChange;
							}
						;
						auto fDrainUntilQuiet = [&]
							{
								for (;;)
								{
									while (fHasChange())
										;

									if (Event.f_WaitTimeout(0.25))
										return;
								}
							}
						;

						CStr SubDir;
						if (bRecursive)
							SubDir = "SubDir";

						{
							DMibTestPath("Create directory");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_CreateDirectory(TestDir + "/SubDir");

							TCSet<CFileChangeNotification::CNotification> Notifications;
							Notifications[fWaitForChange("CreateDir: Change0")];
							Notifications[fWaitForChange("CreateDir: Change1")];
							DMibAssert(Notifications.f_GetLen(), ==, 2);

							auto iChange = Notifications.f_GetIterator();
							auto Change0 = *iChange;
							++iChange;
							auto Change1 = *iChange;
							++iChange;

							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Added);
							DMibExpect(Change0.m_Path, ==, "SubDir");

							DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change1.m_Path, ==, "");

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Create file");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_Touch(TestDir / SubDir / "File.tst");

							TCSet<CFileChangeNotification::CNotification> Notifications;
							Notifications[fWaitForChange("CreateFile: Change0")];
							Notifications[fWaitForChange("CreateFile: Change1")];
							DMibAssert(Notifications.f_GetLen(), ==, 2);

							auto iChange = Notifications.f_GetIterator();
							auto Change0 = *iChange;
							++iChange;
							auto Change1 = *iChange;
							++iChange;

							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Added);
							DMibExpect(Change0.m_Path, ==, SubDir / "File.tst");

							DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change1.m_Path, ==, SubDir);

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Touch file");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_Touch(TestDir / SubDir / "File.tst");

							auto Change0 = fWaitForChange("Touch file: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change0.m_Path, ==, SubDir / "File.tst");

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Rename file");
							DMibExpectFalse(fHasChange() && "Before");

							CFile::fs_RenameFile(TestDir / SubDir / "File.tst", TestDir / "File2.tst");

#ifdef DPlatformFamily_Windows
							if (bRecursive)
							{
								TCSet<CFileChangeNotification::CNotification> Notifications;
								Notifications[fWaitForChange("RenameFile: Change0")];
								Notifications[fWaitForChange("RenameFile: Change1")];
								Notifications[fWaitForChange("RenameFile: Change2")];
								Notifications[fWaitForChange("RenameFile: Change3")];
								DMibAssert(Notifications.f_GetLen(), ==, 4);

								auto iChange = Notifications.f_GetIterator();
								auto Change0 = *iChange;
								++iChange;
								auto Change1 = *iChange;
								++iChange;
								auto Change2 = *iChange;
								++iChange;
								auto Change3 = *iChange;
								++iChange;

								DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Added);
								DMibExpect(Change0.m_Path, ==, "File2.tst");

								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Removed);
								DMibExpect(Change1.m_Path, ==, SubDir / "File.tst");

								DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change2.m_Path, ==, "");

								DMibExpect(Change3.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change3.m_Path, ==, "SubDir");
							}
							else
#endif
							{
								auto Change0 = fWaitForChange("RenameFile: Change0");
								DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Renamed);
								DMibExpect(Change0.m_Path, ==, "File2.tst");
								DMibExpect(Change0.m_PathFrom, ==, SubDir / "File.tst");
								TCSet<CFileChangeNotification::CNotification> Notifications;

								Notifications[fWaitForChange("RenameFile: Change1")];
								if (bRecursive)
								{
									Notifications[fWaitForChange("RenameFile: Change2")];
									DMibAssert(Notifications.f_GetLen(), ==, 2);
								}
								else
									DMibAssert(Notifications.f_GetLen(), ==, 1);

								auto iChange = Notifications.f_GetIterator();
								auto Change1 = *iChange;
								++iChange;

								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change1.m_Path, ==, "");

								if (bRecursive)
								{
									auto Change2 = *iChange;
									++iChange;
									DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change2.m_Path, ==, SubDir);
								}
#ifdef DPlatformFamily_macOS
								if (CSystem::ms_PlatformVersion >= 10'13'00)
								{
									auto Change3 = fWaitForChange("RenameFile: Change3");
									DMibExpect(Change3.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change3.m_Path, ==, "File2.tst");
								}
#endif
							}

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Hard link");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_CreateHardLink(TestDir / "File2.tst", TestDir / "File.tst");

							auto Change0 = fWaitForChange("CreateHardLink: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Added);
							DMibExpect(Change0.m_Path, ==, "File.tst");

							auto Change1 = fWaitForChange("CreateHardLink: Change1");
							DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change1.m_Path, ==, "");

							if (bPollMacOS)
							{
								auto Change2 = fWaitForChange("CreateHardLink: Change2");
								DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change2.m_Path, ==, "File2.tst");

								auto Change3 = fWaitForChange("CreateHardLink: Change3");
								DMibExpect(Change3.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change3.m_Path, ==, "File.tst");
							}
							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Touch hard link");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_Touch(TestDir + "/File.tst");
#ifdef DPlatformFamily_macOS
							auto Change0 = fWaitForChange("TouchHardLink: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change0.m_Path, ==, "File2.tst");
#endif

							auto Change1 = fWaitForChange("TouchHardLink: Change1");
							DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change1.m_Path, ==, "File.tst");

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Rename hard link");
							DMibExpectFalse(fHasChange() && "Before");

							CFile::fs_RenameFile(TestDir / "File.tst", TestDir / "File4.tst");

#ifdef DPlatformFamily_macOS
							if (CSystem::ms_PlatformVersion >= 10'13'00)
							{
								TCSet<CFileChangeNotification::CNotification> Notifications;
								auto Change0 = fWaitForChange("RenameHardLink: Change0");
								auto Change1 = fWaitForChange("RenameHardLink: Change1");
								auto Change2 = fWaitForChange("RenameHardLink: Change2");
								auto Change3 = fWaitForChange("RenameHardLink: Change3");
								Notifications[Change0];
								Notifications[Change1];
								Notifications[Change2];
								Notifications[Change3];
								if (Change0.m_Notification == EFileChangeNotification_Added)
								{
									auto Change4 = fWaitForChange("RenameHardLink: Change3");
									Notifications[Change4];

									auto NotificationsVector = TCVector<CFileChangeNotification::CNotification>::fs_FromContainer(Notifications);
									DMibExpect(NotificationsVector[0].m_Notification, ==, EFileChangeNotification_Added);
									DMibExpect(NotificationsVector[0].m_Path, ==, "File4.tst");
									DMibExpect(NotificationsVector[1].m_Notification, ==, EFileChangeNotification_Removed);
									DMibExpect(NotificationsVector[1].m_Path, ==, "File.tst");
									DMibExpect(NotificationsVector[2].m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(NotificationsVector[2].m_Path, ==, "");
									DMibExpect(NotificationsVector[3].m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(NotificationsVector[3].m_Path, ==, "File2.tst");
									DMibExpect(NotificationsVector[4].m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(NotificationsVector[4].m_Path, ==, "File4.tst");
								}
								else
								{
									auto NotificationsVector = TCVector<CFileChangeNotification::CNotification>::fs_FromContainer(Notifications);

									DMibExpect(NotificationsVector[0].m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(NotificationsVector[0].m_Path, ==, "");
									DMibExpect(NotificationsVector[1].m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(NotificationsVector[1].m_Path, ==, "File2.tst");
									DMibExpect(NotificationsVector[2].m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(NotificationsVector[2].m_Path, ==, "File4.tst");
									DMibExpect(NotificationsVector[3].m_Notification, ==, EFileChangeNotification_Renamed);
									DMibExpect(NotificationsVector[3].m_Path, ==, "File4.tst");
									DMibExpect(NotificationsVector[3].m_PathFrom, ==, "File.tst");
								}
							}
							else
#endif
							{
								auto Change0 = fWaitForChange("RenameHardLink: Change0");
								DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Renamed);
								DMibExpect(Change0.m_Path, ==, "File4.tst");
								DMibExpect(Change0.m_PathFrom, ==, "File.tst");

								auto Change1 = fWaitForChange("RenameHardLink: Change1");
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change1.m_Path, ==, "");
							}

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Rename hard link to different dir");
							DMibExpectFalse(fHasChange() && "Before");

							CFile::fs_RenameFile(TestDir / "File2.tst", TestDir / SubDir / "File3.tst");

#ifdef DPlatformFamily_Windows
							if (bRecursive)
							{
								TCSet<CFileChangeNotification::CNotification> Notifications;
								Notifications[fWaitForChange("RenameHardLink2: Change0")];
								Notifications[fWaitForChange("RenameHardLink2: Change1")];
								Notifications[fWaitForChange("RenameHardLink2: Change2")];
								Notifications[fWaitForChange("RenameHardLink2: Change3")];
								{
									while (true)
									{
										CFileChangeNotification::CNotification Notification;
										if (!fTryWaitForChange("RenameHardLink2: Change4", Notification))
											break;
										if (Notifications.f_FindEqual(Notification))
											continue;
										Notifications[Notification];
										break;
									}
								}

								umint ExpectedLen = 4;
								if (Notifications.f_GetLen() == 5)
									ExpectedLen = 5;

								DMibAssert(Notifications.f_GetLen(), ==, ExpectedLen);

								auto iNotification = Notifications.f_GetIterator();
								auto Change0 = *iNotification;
								++iNotification;
								auto Change1 = *iNotification;
								++iNotification;
								auto Change2 = *iNotification;
								++iNotification;
								auto Change3 = *iNotification;
								++iNotification;

								CFileChangeNotification::CNotification Change4;
								if (ExpectedLen == 5)
								{
									Change4 = *iNotification;
									++iNotification;
								}

								DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Added);
								DMibExpect(Change0.m_Path, ==, "SubDir/File3.tst");

								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Removed);
								DMibExpect(Change1.m_Path, ==, "File2.tst");

								DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change2.m_Path, ==, "");

								DMibExpect(Change3.m_Notification, ==, EFileChangeNotification_Modified);
								DMibTest(DMibExpr(Change3.m_Path) == DMibExpr("SubDir") || DMibExpr(Change3.m_Path) == DMibExpr("File2.tst"));

								if (ExpectedLen == 5)
								{
									DMibExpect(Change4.m_Notification, ==, EFileChangeNotification_Modified);
									DMibTest(DMibExpr(Change4.m_Path) == DMibExpr("SubDir/File3.tst") || DMibExpr(Change4.m_Path) == DMibExpr("SubDir"));
								}
							}
							else
							{
								TCSet<CFileChangeNotification::CNotification> Notifications;
								Notifications[fWaitForChange("RenameHardLink2: Change0")];
								Notifications[fWaitForChange("RenameHardLink2: Change1")];
								Notifications[fWaitForChange("RenameHardLink2: Change2")];
								DMibAssert(Notifications.f_GetLen(), ==, 3);
								auto iNotification = Notifications.f_GetIterator();
								auto Change0 = *iNotification;
								++iNotification;
								auto Change1 = *iNotification;
								++iNotification;
								auto Change2 = *iNotification;
								++iNotification;

								DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change0.m_Path, ==, "");

								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
								DMibTest(DMibExpr(Change1.m_Path) == DMibExpr("File3.tst") || DMibExpr(Change1.m_Path) == DMibExpr("File2.tst"));

								DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Renamed);
								DMibExpect(Change2.m_Path, ==, "File3.tst");
								DMibExpect(Change2.m_PathFrom, ==, "File2.tst");
							}
#else
							{
								auto Change1 = fWaitForChange("RenameHardLink2: Change1");
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Renamed);
								DMibExpect(Change1.m_Path, ==, SubDir / "File3.tst");
								DMibExpect(Change1.m_PathFrom, ==, "File2.tst");

								TCSet<CFileChangeNotification::CNotification> Notifications;
								Notifications[fWaitForChange("RenameHardLink2: Change2")];
								if (bRecursive)
								{
									Notifications[fWaitForChange("RenameHardLink2: Change3")];
									DMibAssert(Notifications.f_GetLen(), ==, 2);
								}
								else
									DMibAssert(Notifications.f_GetLen(), ==, 1);

								auto iChange = Notifications.f_GetIterator();
								auto Change2 = *iChange;
								++iChange;

								DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change2.m_Path, ==, "");

								if (bRecursive)
								{
									auto Change3 = *iChange;
									++iChange;
									DMibExpect(Change3.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change3.m_Path, ==, "SubDir");
								}

#	ifdef DPlatformFamily_macOS
								if (CSystem::ms_PlatformVersion >= 10'13'00)
								{
									auto Change4 = fWaitForChange("RenameHardLink2: Change4");
									auto Change5 = fWaitForChange("RenameHardLink2: Change5");
									if (!bRecursive)
										fg_Swap(Change4, Change5);
									DMibExpect(Change4.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change4.m_Path, ==, SubDir / "File3.tst");
									DMibExpect(Change5.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change5.m_Path, ==, "File4.tst");
								}
#	endif
							}
#endif

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Rename subdir");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_RenameFile(TestDir + "/SubDir", TestDir + "/SubDir2");

							auto Change0 = fWaitForChange("RenameSubDir: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Renamed);
							DMibExpect(Change0.m_Path, ==, "SubDir2");
							DMibExpect(Change0.m_PathFrom, ==, "SubDir");

							if (bRecursive)
							{
								auto Change1 = fWaitForChange("RenameSubDir: Change1");
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Renamed);
								DMibExpect(Change1.m_Path, ==, "SubDir2/File3.tst");
								DMibExpect(Change1.m_PathFrom, ==, "SubDir/File3.tst");
							}

							auto Change2 = fWaitForChange("RenameSubDir: Change2");
							DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change2.m_Path, ==, "");

#ifdef DPlatformFamily_macOS
							if (CSystem::ms_PlatformVersion >= 10'13'00)
							{
								auto Change3 = fWaitForChange("RenameSubDir: Change2");
								DMibExpect(Change3.m_Notification, ==, EFileChangeNotification_Modified);
								DMibExpect(Change3.m_Path, ==, "SubDir2");
							}
#endif
							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Delete hardlink");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_DeleteFile(TestDir + "/File4.tst");

							auto Change0 = fWaitForChange("Delete hardlink: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Removed);
							DMibExpect(Change0.m_Path, ==, "File4.tst");

							auto Change1 = fWaitForChange("Delete hardlink: Change1");
							DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change1.m_Path, ==, "");

#ifdef DPlatformFamily_macOS
							if (CSystem::ms_PlatformVersion >= 10'13'00)
							{
								if (!bRecursive)
								{
									auto Change2 = fWaitForChange("Delete hardlink: Change2");
									DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change2.m_Path, ==, "File3.tst");
								}
							}
#endif

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Move directory outside tree");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_RenameFile(TestDir + "/SubDir2", CFile::fs_GetPath(TestDir) + "/SubDir2");

							auto Change0 = fWaitForChange("Move directory outside tree: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Removed);
							DMibExpect(Change0.m_Path, ==, "SubDir2");

							if (bRecursive)
							{
								auto Change1 = fWaitForChange("Move directory outside tree: Change1");
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Removed);
								DMibExpect(Change1.m_Path, ==, "SubDir2/File3.tst");
							}

							auto Change2 = fWaitForChange("Move directory outside tree: Change1");
							DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change2.m_Path, ==, "");

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Move directory into tree");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_RenameFile(CFile::fs_GetPath(TestDir) + "/SubDir2", TestDir + "/SubDir2");

							auto Change0 = fWaitForChange("Move directory into tree: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Added);
							DMibExpect(Change0.m_Path, ==, "SubDir2");

							if (bRecursive)
							{
								auto Change1 = fWaitForChange("Move directory into tree: Change1");
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Added);
								DMibExpect(Change1.m_Path, ==, "SubDir2/File3.tst");
							}

							auto Change2 = fWaitForChange("Move directory into tree: Change1");
							DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change2.m_Path, ==, "");

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Move directory outside tree 2");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_RenameFile(TestDir + "/SubDir2", CFile::fs_GetPath(TestDir) + "/SubDir2");

							auto Change0 = fWaitForChange("Move directory outside tree 2: Change0");
							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Removed);
							DMibExpect(Change0.m_Path, ==, "SubDir2");

							if (bRecursive)
							{
								auto Change1 = fWaitForChange("Move directory outside tree 2: Change1");
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Removed);
								DMibExpect(Change1.m_Path, ==, "SubDir2/File3.tst");
							}

							auto Change2 = fWaitForChange("Move directory outside tree 2: Change1");
							DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
							DMibExpect(Change2.m_Path, ==, "");

							DMibExpectFalse(fHasChange() && "After");
						}
						fSleep();
						{
							DMibTestPath("Delete directory outside tree");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_DeleteDirectoryRecursive(CFile::fs_GetPath(TestDir) + "/SubDir2");
							fSleep();
							DMibExpectFalse(fHasChange() && "After");
						}
						// Test for inotify edge case: when a directory is moved from one location to another
						// within the watched tree, and the destination structure is created first (triggering
						// recursive watching), inotify_add_watch returns the same descriptor for the moved
						// directory because it's the same inode. This tests that notifications still work
						// correctly at the new location.
						if (bRecursive)
						{
							fSleep();
							{
								DMibTestPath("Move directory from SyncTemp to nested destination (inotify edge case)");

								// Create a source directory in a sibling location (like SyncTemp)
								CStr SyncTempDir = TestDir + "/SyncTemp";
								CFile::fs_CreateDirectory(SyncTempDir);
								CStr SourceDir = SyncTempDir + "/SourceDir";
								CFile::fs_CreateDirectory(SourceDir);

								// Create a file inside the source directory
								CStr SourceFile = SourceDir + "/TestFile.txt";
								CFile::fs_WriteStringToFile(SourceFile, "Initial content");

								// Drain notifications from setup
								while (true)
								{
									auto Notification = fWaitForChange("Setup");
									if (Notification.m_Notification == EFileChangeNotification_Added && Notification.m_Path == "SyncTemp/SourceDir/TestFile.txt")
										break;
								}

								fDrainUntilQuiet(); // The rest of modified

								DMibExpectFalse(fHasChange() && "Before");

								// Write to the source file to create notification backlog
								for (int iWrite = 0; iWrite < 10; ++iWrite)
									CFile::fs_WriteStringToFile(SourceFile, CStr::CFormat("Content {}") << iWrite);

								// Quickly move source directory into nested destination
								// This triggers the "Watch tree mismatch" scenario in inotify
								// Create nested destination structure inside watched tree
								// This will trigger recursive watching BEFORE the move completes
								CStr DestParent = TestDir + "/Dest/Nested/Path";
								CFile::fs_CreateDirectory(DestParent);

								CStr DestDir = DestParent + "/SourceDir";
								CFile::fs_RenameFile(SourceDir, DestDir);

								// Drain all notifications from the move
								// We need to wait for both file notifications AND directory notifications
								TCSet<CFileChangeNotification::CNotification> MoveNotifications;

								umint nFileFound = 0;
								umint nDirFound = 0;
								while (nFileFound < 2 || nDirFound < 2)
								{
									auto Notification = fWaitForChange("MoveFromSyncTemp");
									MoveNotifications[Notification];

									// File notification: need both Removed AND Added, or a single Renamed
									if (Notification.m_Notification == EFileChangeNotification_Removed && Notification.m_Path == "SyncTemp/SourceDir/TestFile.txt")
										++nFileFound;
									if (Notification.m_Notification == EFileChangeNotification_Added && Notification.m_Path == "Dest/Nested/Path/SourceDir/TestFile.txt")
										++nFileFound;
									if (Notification.m_Notification == EFileChangeNotification_Renamed && Notification.m_PathFrom == "SyncTemp/SourceDir/TestFile.txt")
										nFileFound += 2;

									// Directory notification: need both Removed AND Added, or a single Renamed
									if (Notification.m_Notification == EFileChangeNotification_Removed && Notification.m_Path == "SyncTemp/SourceDir")
										++nDirFound;
									if (Notification.m_Notification == EFileChangeNotification_Added && Notification.m_Path == "Dest/Nested/Path/SourceDir")
										++nDirFound;
									if (Notification.m_Notification == EFileChangeNotification_Renamed && Notification.m_PathFrom == "SyncTemp/SourceDir")
										nDirFound += 2;
								}

								while (fHasChange())
									; // The rest of modified

								// Verify we got Added notification for the destination path
								bool bFoundAdded = false;
								for (auto const &Notification : MoveNotifications)
								{
									if (Notification.m_Notification == EFileChangeNotification_Added && Notification.m_Path.f_EndsWith("SourceDir"))
									{
										bFoundAdded = true;
										break;
									}
									if (Notification.m_Notification == EFileChangeNotification_Renamed && Notification.m_Path.f_EndsWith("SourceDir"))
									{
										bFoundAdded = true;
										break;
									}
								}
								DMibExpectTrue(bFoundAdded);

								// Verify we got Removed notification for the source directory
								bool bFoundRemovedDir = false;
								for (auto const &Notification : MoveNotifications)
								{
									if (Notification.m_Notification == EFileChangeNotification_Removed && Notification.m_Path == "SyncTemp/SourceDir")
									{
										bFoundRemovedDir = true;
										break;
									}
									if (Notification.m_Notification == EFileChangeNotification_Renamed && Notification.m_PathFrom == "SyncTemp/SourceDir")
									{
										bFoundRemovedDir = true;
										break;
									}
								}
								DMibExpectTrue(bFoundRemovedDir);

								// Verify we got Removed notification for the child file (recursive)
								bool bFoundRemovedFile = false;
								for (auto const &Notification : MoveNotifications)
								{
									if (Notification.m_Notification == EFileChangeNotification_Removed && Notification.m_Path == "SyncTemp/SourceDir/TestFile.txt")
									{
										bFoundRemovedFile = true;
										break;
									}
									if (Notification.m_Notification == EFileChangeNotification_Renamed && Notification.m_PathFrom == "SyncTemp/SourceDir/TestFile.txt")
									{
										bFoundRemovedFile = true;
										break;
									}
								}
								DMibExpectTrue(bFoundRemovedFile);

								// Critical test: write to file at NEW location
								// Verify we receive modification notification
								fDrainUntilQuiet(); // Drain any remaining notifications
								DMibExpectFalse(fHasChange() && "Before new location write");

								CStr NewFile = DestDir + "/TestFile.txt";
								CFile::fs_WriteStringToFile(NewFile, "Modified at new location");

								// Wait for the correct modification notification (skip root directory modifications)
								while (true)
								{
									auto ModifyChange = fWaitForChange("Modify at new location");
									if (ModifyChange.m_Notification == EFileChangeNotification_Modified && ModifyChange.m_Path == "Dest/Nested/Path/SourceDir/TestFile.txt")
										break;
								}

								// Cleanup
								CFile::fs_DeleteDirectoryRecursive(TestDir + "/Dest");
								CFile::fs_DeleteDirectoryRecursive(SyncTempDir);

								// Drain cleanup notifications
								while (true)
								{
									auto Notification = fWaitForChange("Cleanup");
									if (Notification.m_Notification == EFileChangeNotification_Removed && Notification.m_Path == "SyncTemp")
										break;
								}
								fDrainUntilQuiet(); // The rest of modified
								DMibExpectFalse(fHasChange() && "AfterCleanup");
							}
						}
#ifndef DPlatformFamily_Windows
						fSleep();
						{
							DMibTestPath("Delete self");
							DMibExpectFalse(fHasChange() && "Before");
							CFile::fs_DeleteDirectoryRecursive(TestDir);
							TCSet<CFileChangeNotification::CNotification> Notifications;
							Notifications[fWaitForChange("Delete self: Change0")];
							if (!bRecursive)
							{
								Notifications[fWaitForChange("Delete self: Change1")];

#	ifndef DPlatformFamily_macOS
								CFileChangeNotification::CNotification Notification;
								if (fTryWaitForChange("Delete self: Change2", Notification))
									Notifications[Notification];

								DMibAssert(Notifications.f_GetLen(), >=, 2);
#	else
								DMibAssert(Notifications.f_GetLen(), ==, 2);
#	endif
							}
							else
								DMibAssert(Notifications.f_GetLen(), ==, 1);

							auto iChange = Notifications.f_GetIterator();
							auto Change0 = *iChange;
							++iChange;

							DMibExpect(Change0.m_Notification, ==, EFileChangeNotification_Removed);
							DMibExpect(Change0.m_Path, ==, "");
							if (!bRecursive)
							{
								auto Change1 = *iChange;
								++iChange;
								DMibExpect(Change1.m_Notification, ==, EFileChangeNotification_Removed);
								DMibExpect(Change1.m_Path, ==, "File3.tst");

								if (iChange)
								{
									auto Change2 = *iChange;
									++iChange;
									DMibExpect(Change2.m_Notification, ==, EFileChangeNotification_Modified);
									DMibExpect(Change2.m_Path, ==, "");
								}
							}
							DMibExpectFalse(fHasChange() && "After");
						}
#endif
						FileChangeNotification.f_Close();
					}

					{
						DMibTestPath("File attrib");
						CFile File;
						File.f_Open(TestFileName, EFileOpen_Write);
						File.f_Write("Testing", 7);
						File.f_SetAttributes(EFileAttrib_ReadOnly);
						DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable)) == DMibExpr(EFileAttrib_ReadOnly));
						File.f_SetAttributes(EFileAttrib_None);
						DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(EFileAttrib_ReadOnly | EFileAttrib_Executable)) == DMibExpr(EFileAttrib_None));
						File.f_Close();
					}

					auto fCheckAttribs = [&](EFileAttrib _SetAttrib, EFileAttrib _ExpectAttribMask, EFileAttrib _ExpectAttrib, EFileAttrib _ClearAttrib)
						{
							CFile File;
							File.f_Open(TestFileName + ".attrib", EFileOpen_Write, _SetAttrib);
							File.f_Write("Testing", 7);
							DMibTest((DMibExpr(File.f_GetAttributes()) & DMibExpr(_ExpectAttribMask)) == DMibExpr(_ExpectAttrib));
							File.f_SetAttributes(_ClearAttrib);
							File.f_Close();
						}
					;

					auto fCheckTestFileOpenAttribs = [&](EFileAttrib _SetAttrib, EFileAttrib _ExpectAttribMask, EFileAttrib _ExpectAttrib, EFileAttrib _ClearAttrib)
						{
							{
								DMibTestPath("New file");
								fCheckAttribs(_SetAttrib, _ExpectAttribMask, _ExpectAttrib, _ClearAttrib);
							}
							{
								DMibTestPath("Existing file");
								fCheckAttribs(_SetAttrib, _ExpectAttribMask, _ExpectAttrib, _ClearAttrib);
							}
							CFile::fs_DeleteFile(TestFileName + ".attrib");
						}
					;

					{
						DMibTestPath("File open attrib");
						fCheckTestFileOpenAttribs(EFileAttrib_ReadOnly, EFileAttrib_ReadOnly | EFileAttrib_Executable, EFileAttrib_ReadOnly, EFileAttrib_None);
					}

					{
						DMibTestPath("File open unix attrib");
						fCheckTestFileOpenAttribs
							(
								EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_GroupRead
								, EFileAttrib_AllUnixPermissions
								, EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_GroupRead
								, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite
							)
						;
					}

					{
						DMibTestPath("Read back");
						CFile File;
						File.f_Open(TestFileName, EFileOpen_Read);
						ch8 Temp[8];
						NMib::NMemory::fg_MemClear(Temp);
						File.f_Read(Temp, 7);
						File.f_Close();
						DMibTest(DMibExpr(fg_StrCmp(Temp, "Testing") == 0));
					}

					// Copy
					{
						DMibTestPath("Copy");
						CFile::fs_CopyFile(TestFileName, TestFileName2);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
						DMibTest(DMibExpr(TCThrowsException<NMib::NFile::CExceptionFile>()) == DMibLExpr(CFile::fs_CopyFile(TestFileName + "NotExists", TestFileName2)));

						CFile::fs_DeleteFile(TestFileName2);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
					}

					// Copy Progress
					{
						DMibTestPath("Copy progress");
						CProgress Progress;
						CFile::fs_CopyFile(TestFileName, TestFileName2, Progress);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
#ifdef DPlatformFamily_macOS
						DMibTest(DMibExpr(Progress.m_bCalled) == DMibExpr(true));
#endif
						DMibTest(DMibExpr(TCThrowsException<NMib::NFile::CExceptionFile>()) == DMibLExpr(CFile::fs_CopyFile(TestFileName + "NotExists", TestFileName2, Progress)));
						CFile::fs_DeleteFile(TestFileName2);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
					}

					// Copy Raw
					{
						DMibTestPath("Copy raw");
						CFile::fs_CopyFileRaw(TestFileName, TestFileName2);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
						CFile::fs_DeleteFile(TestFileName2);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
					}

					// Copy Diff
					{
						DMibTestPath("Copy diff");
						CFile::fs_CopyFileDiff(TestFileName, TestFileName2, true);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
						CFile::fs_DeleteFile(TestFileName2);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));
					}

					// Rename file
					{
						DMibTestPath("Rename");
						CFile::fs_CopyFile(TestFileName, TestFileName2);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));

						CFile::fs_RenameFile(TestFileName2, TestFileName3);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName3, EFileAttrib_File)));

						DMibTest(DMibExpr(TCThrowsException<NMib::NFile::CExceptionFile>()) == DMibLExpr(CFile::fs_RenameFile(TestFileName2 + "NotExist", TestFileName3)));

						CFile::fs_DeleteFile(TestFileName3);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName3, EFileAttrib_File)));
					}

					// Rename directory
					{
						DMibTestPath("Rename");
						CStr TestDir = TestFileDir + "/RenameDir";
						CStr TestDirRename = TestFileDir + "/RenameDir2";
						CFile::fs_CreateDirectory(TestDir);
						CFile::fs_CopyFile(TestFileName, TestDir + "/TestFile");

						DMibTest(DMibExpr(CFile::fs_FileExists(TestDir, EFileAttrib_Directory)));

						CFile::fs_RenameFile(TestDir, TestDirRename);
						DMibTest(!DMibExpr(CFile::fs_FileExists(TestDir)));
						DMibTest(!DMibExpr(CFile::fs_FileExists(TestDir + "/TestFile")));
						DMibTest(DMibExpr(CFile::fs_FileExists(TestDirRename, EFileAttrib_Directory)));
						DMibTest(DMibExpr(CFile::fs_FileExists(TestDirRename + "/TestFile")));

						if (CFile::fs_FileExists(TestDir))
							CFile::fs_DeleteDirectoryRecursive(TestDir);

						if (CFile::fs_FileExists(TestDirRename))
							CFile::fs_DeleteDirectoryRecursive(TestDirRename);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestDirRename)));
					}

					// Rename process
					{
						DMibTestPath("Rename progress");

						CProgress Progress;
						CFile::fs_CopyFile(TestFileName, TestFileName2);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName2, EFileAttrib_File)));

						CFile::fs_RenameFile(TestFileName2, TestFileName3, Progress);
						DMibTest(DMibExpr(CFile::fs_FileExists(TestFileName3, EFileAttrib_File)));
						DMibTest(DMibExpr(Progress.m_bCalled) == DMibExpr(false));

						DMibTest(DMibExpr(TCThrowsException<NMib::NFile::CExceptionFile>()) == DMibLExpr(CFile::fs_RenameFile(TestFileName2 + "NotExist", TestFileName3, Progress)));

						CFile::fs_DeleteFile(TestFileName3);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName3, EFileAttrib_File)));
					}

					// Free Space
					{
						DMibTest(DMibExpr(CFile::fs_GetFreeSpace(TestFileDir)) != DMibExpr(0));
					}

					// File Size
					{
						DMibTest(DMibExpr(CFile::fs_GetFileSize(TestFileName)) == DMibExpr(7));
					}

					{
						DMibTestPath("Delete");
						CFile::fs_DeleteFile(TestFileName);
						DMibTest(DMibExpr(!CFile::fs_FileExists(TestFileName)));
					}

					if (!FirstTestFileDir.f_IsEmpty())
					{
						CFile::fs_DeleteDirectoryRecursive(FirstTestFileDir);
						DMibTest(DMibExpr(!CFile::fs_FileExists(FirstTestFileDir, EFileAttrib_Directory)));
					}
				}
			}
		};

#ifdef DPlatformFamily_Windows
		// The child rename uses the tracked directory name, including its leading space, in the old path.
		DMibTestSuite("Notification names keep spaces")
		{
			if (!CFileChangeNotification::fs_Supported())
				return;

			CStr WatchDir = CFile::fs_GetProgramDirectory() / "FileTestNotificationNames";
			if (CFile::fs_FileExists(WatchDir))
				CFile::fs_DeleteDirectoryRecursive(WatchDir);
			CFile::fs_CreateDirectory(WatchDir);
			fg_TestAddCleanupPath(WatchDir);

			NThread::CEventAutoReset Event;
			CFileChangeNotification FileChangeNotification;
			FileChangeNotification.f_Open(WatchDir, EFileChange_Recursive | EFileChange_FileName | EFileChange_DirectoryName, &Event);

			auto fWaitFor = [&](auto &&_fMatches)
				{
					for (;;)
					{
						CFileChangeNotification::CNotification Notification;
						while (!FileChangeNotification.f_GetNotification(Notification))
							DMibExpectFalse(Event.f_WaitTimeout(10.0))(ETest_FailAndStop)(ETestFlag_Aggregated);

						if (_fMatches(Notification))
							return Notification;
					}
				}
			;

			CFile::fs_CreateDirectory(WatchDir / " Spaced");
			CFile::fs_WriteStringToFile(WatchDir / " Spaced/Inner.txt", "Inner", false);
			fWaitFor
				(
					[](CFileChangeNotification::CNotification const &_Notification)
					{
						return _Notification.m_Path == " Spaced/Inner.txt";
					}
				)
			;

			CFile::fs_RenameFile(WatchDir / " Spaced", WatchDir / "Renamed");
			auto Renamed = fWaitFor
				(
					[](CFileChangeNotification::CNotification const &_Notification)
					{
						return _Notification.m_Notification == EFileChangeNotification_Renamed && _Notification.m_PathFrom.f_EndsWith("Inner.txt");
					}
				)
			;
			DMibExpect(Renamed.m_PathFrom, ==, " Spaced/Inner.txt");
			DMibExpect(Renamed.m_Path, ==, "Renamed/Inner.txt");

			FileChangeNotification.f_Close();
		};
#endif

#ifdef DPlatformFamily_macOS
		// /tmp resolves to /private/tmp, so the events name a root the watcher was never given
		DMibTestSuite("Path hints under an aliased root")
		{
			if (!CFileChangeNotification::fs_Supported())
				return;

			CStr WatchDir = "/tmp/Malterlib_FileTest_Hints";
			if (CFile::fs_FileExists(WatchDir))
				CFile::fs_DeleteDirectoryRecursive(WatchDir);
			CFile::fs_CreateDirectory(WatchDir);
			fg_TestAddCleanupPath(WatchDir);

			NThread::CEventAutoReset Event;
			CFileChangeNotification FileChangeNotification;
			FileChangeNotification.f_Open(WatchDir, EFileChange_Recursive | EFileChange_Write | EFileChange_FileName | EFileChange_PathHintsOnly, &Event);

			CFile::fs_WriteStringToFile(WatchDir + "/File.txt", "Hint");

			for (;;)
			{
				CFileChangeNotification::CNotification Notification;
				while (!FileChangeNotification.f_GetNotification(Notification))
					DMibExpectFalse(Event.f_WaitTimeout(10.0))(ETest_FailAndStop)(ETestFlag_Aggregated);

				DMibExpectFalse(Notification.m_Path.f_StartsWith("../"))(ETestFlag_Aggregated);

				if (Notification.m_Path == "File.txt")
					break;
			}

			FileChangeNotification.f_Close();
		};
#endif

		CStr ProtectedFolder;
		CStr UnprotectedFolder;
		CStr ProtectedButExecutableExe;

#ifdef DPlatformFamily_Windows
		ProtectedFolder = "C:\\System Volume Information";
		UnprotectedFolder = CFile::fs_GetProgramDirectory();
		ProtectedButExecutableExe = "C:\\Windows\\notepad.exe";
#else
//#warning File Permissions tests not implemented for this platform!
#endif

		DMibTestSuite(CTestCategory("Other volume") << CTestGroup("Manual"))
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestOtherVolume";

			CStr TestFileDir = RootPath + "/FileTest";
			CStr TestFileName = TestFileDir + "/TestFile";
			CFile::fs_CreateDirectory(TestFileDir);
			{
				CFile File;
				File.f_Open(TestFileName, EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write("Testing", 7);
				File.f_Close();
			}

			CStr RenameDest = CFile::fs_GetTemporaryDirectory();

			// Rename directory
			{
				DMibTestPath("Rename Directory");
				CStr TestDir = TestFileDir + "/RenameDir";
				CStr TestDirRename = RenameDest + "/RenameDir2";
				if (CFile::fs_FileExists(TestDirRename))
					CFile::fs_DeleteDirectoryRecursive(TestDirRename);

				CFile::fs_CreateDirectory(RenameDest);
				CFile::fs_CreateDirectory(TestDir);
				CFile::fs_CopyFile(TestFileName, TestDir + "/TestFile");

				DMibTest(DMibExpr(TCThrowsException<NMib::NFile::CExceptionFile>()) == DMibLExpr(CFile::fs_RenameFile(TestDir, TestDirRename)));

				DMibTest(DMibExpr(!CFile::fs_FileExists(TestDirRename)));

				if (CFile::fs_FileExists(TestDir))
					CFile::fs_DeleteDirectoryRecursive(TestDir);

				DMibTest(DMibExpr(!CFile::fs_FileExists(TestDir)));
			}
			// Rename File
			{
				DMibTestPath("Rename File");
				CStr TestDir = TestFileDir + "/RenameDir";
				CStr TestDirRename = RenameDest + "/RenameDir2";
				if (CFile::fs_FileExists(TestDirRename))
					CFile::fs_CreateDirectory(TestDirRename);

				CFile::fs_CreateDirectory(TestDir);
				CFile::fs_CopyFile(TestFileName, TestDir + "/TestFile");
				CFile::fs_CreateDirectory(TestDirRename);
				CFile::fs_RenameFile(TestDir + "/TestFile", TestDirRename + "/TestFile");

				DMibTest(DMibExpr(!CFile::fs_FileExists(TestDir + "/TestFile")));
				DMibTest(DMibExpr(CFile::fs_FileExists(TestDirRename + "/TestFile")));

				if (CFile::fs_FileExists(TestDir))
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				if (CFile::fs_FileExists(TestDirRename))
					CFile::fs_DeleteDirectoryRecursive(TestDirRename);

				DMibTest(DMibExpr(!CFile::fs_FileExists(TestDir)));
			}
		};

		DMibTestSuite("Permissions")
		{
			if (!ProtectedFolder.f_IsEmpty())
			{
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedFolder, EFileRight_Read)) == DMibExpr(ECheckFileRights_NoAccess));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedFolder, EFileRight_Write)) == DMibExpr(ECheckFileRights_NoAccess));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedFolder, EFileRight_Write | EFileRight_Read)) == DMibExpr(ECheckFileRights_NoAccess));
			}

			if (!UnprotectedFolder.f_IsEmpty())
			{
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(UnprotectedFolder, EFileRight_Read)) == DMibExpr(ECheckFileRights_Access));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(UnprotectedFolder, EFileRight_Write)) == DMibExpr(ECheckFileRights_Access));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(UnprotectedFolder, EFileRight_Write | EFileRight_Read)) == DMibExpr(ECheckFileRights_Access));
			}

			if (!ProtectedButExecutableExe.f_IsEmpty())
			{
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedButExecutableExe, EFileRight_Read)) == DMibExpr(ECheckFileRights_Access));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedButExecutableExe, EFileRight_Write)) == DMibExpr(ECheckFileRights_NoAccess));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedButExecutableExe, EFileRight_Write | EFileRight_Read)) == DMibExpr(ECheckFileRights_NoAccess));
				DMibTest(DMibExpr(CFile::fs_CheckFileRights(ProtectedButExecutableExe, EFileRight_Execute)) == DMibExpr(ECheckFileRights_Access));
			}
		};

		DMibTestSuite("Permissions_ReadOnlyFile")
		{
			CStr TestDir = fg_CreateOwnTestDirectory("FileTestReadOnlyRights");
			CStr TestFile = TestDir / "File";
			CStr TestSubDir = TestDir / "Directory";

#ifdef DPlatformFamily_Windows
			EFileAttrib ReadOnlyAttributes = EFileAttrib_ReadOnly;
			EFileAttrib WritableAttributes = EFileAttrib_None;

			bool bRefusalApplies = true;
#else
			EFileAttrib ReadOnlyAttributes = EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserExecute;
			EFileAttrib WritableAttributes = ReadOnlyAttributes | EFileAttrib_UserWrite;

			// Root can bypass the mode bits used here to deny writes.
			bool bRefusalApplies = NSys::fg_UserManagement_GetProcessEffectiveUser() != "0";
#endif

			CFile::fs_CreateDirectory(TestSubDir);
			CFile::fs_WriteStringToFile(TestFile, CStr("Data"), false);

			// Restore write access before removal. Run cleanup explicitly on success so cleanup errors fail the test.
			auto fRemoveTestDirectory = [&]
				{
					if (CFile::fs_FileExists(TestFile))
						CFile::fs_SetAttributes(TestFile, WritableAttributes);
					if (CFile::fs_FileExists(TestSubDir))
						CFile::fs_SetAttributes(TestSubDir, WritableAttributes);
					if (CFile::fs_FileExists(TestDir))
						CFile::fs_DeleteDirectoryRecursive(TestDir, true);
				}
			;

			auto RemoveTestDirectoryOnException = g_OnScopeExitCatch / [&]
				{
					fRemoveTestDirectory();
				}
			;

			CFile::fs_SetAttributes(TestFile, ReadOnlyAttributes);
			CFile::fs_SetAttributes(TestSubDir, ReadOnlyAttributes);

			if (bRefusalApplies)
				DMibExpect(CFile::fs_CheckFileRights(TestFile, EFileRight_Write), ==, ECheckFileRights_NoAccess);

			DMibExpect(CFile::fs_CheckFileRights(TestFile, EFileRight_Read), ==, ECheckFileRights_Access);

			DMibExpect(CFile::fs_CheckFileRights(TestFile, EFileRight_None), ==, ECheckFileRights_Access);
			DMibExpect(CFile::fs_CheckFileRights(TestDir / "Missing", EFileRight_None), ==, ECheckFileRights_DoesNotExist);
#ifndef DPlatformFamily_Windows
			if (bRefusalApplies)
			{
				DMibTestPath("Unreadable");

				CFile::fs_SetAttributes(TestFile, EFileAttrib_UnixAttributesValid | EFileAttrib_UserWrite);

				ECheckFileRights ReadRights = CFile::fs_CheckFileRights(TestFile, EFileRight_Read);
				ECheckFileRights NoRights = CFile::fs_CheckFileRights(TestFile, EFileRight_None);

				// CAP_DAC_READ_SEARCH can allow a non-root process to read the file despite its mode.
				bool bReadRefused = false;
				try
				{
					CFile::fs_ReadStringFromFile(TestFile);
				}
				catch (CExceptionFile const &)
				{
					bReadRefused = true;
				}

				CFile::fs_SetAttributes(TestFile, WritableAttributes);

				if (bReadRefused)
					DMibExpect(ReadRights, ==, ECheckFileRights_NoAccess);

				DMibExpect(NoRights, ==, ECheckFileRights_Access);
			}
#endif
#ifdef DPlatformFamily_Windows
			// Windows ignores the directory's read-only attribute when creating files.
			DMibExpect(CFile::fs_CheckFileRights(TestSubDir, EFileRight_Write), ==, ECheckFileRights_Access);
#endif

			CFile::fs_SetAttributes(TestFile, WritableAttributes);
			CFile::fs_SetAttributes(TestSubDir, WritableAttributes);

			DMibExpect(CFile::fs_CheckFileRights(TestFile, EFileRight_Write), ==, ECheckFileRights_Access);

#ifdef DPlatformFamily_macOS
			{
				DMibTestPath("Immutable");

				// On macOS this sets the user immutable flag, which blocks writes even by root.
				CFile::fs_SetAttributes(TestFile, WritableAttributes | EFileAttrib_ReadOnly);

				ECheckFileRights Rights = CFile::fs_CheckFileRights(TestFile, EFileRight_Write);

				CFile::fs_SetAttributes(TestFile, WritableAttributes);

				DMibExpect(Rights, ==, ECheckFileRights_NoAccess);
			}
#endif

			RemoveTestDirectoryOnException.f_Clear();
			fRemoveTestDirectory();
		};

		DMibTestSuite("Writable Attributes")
		{
			bool bPermissions = (CFile::fs_GetSupportedAttributes() & EFileAttrib_UserWrite) != EFileAttrib_None;
			DMibExpectFalse(CFile::fs_IsFileWritable(EFileAttrib_File | EFileAttrib_ReadOnly | EFileAttrib_UserWrite));
			DMibExpectTrue(CFile::fs_IsFileWritable(EFileAttrib_File | EFileAttrib_UserWrite));
			DMibExpect(CFile::fs_IsFileWritable(EFileAttrib_File), ==, !bPermissions);

			CStr Path = CFile::fs_GetProgramDirectory() / "TestWritableAttributes.txt";
			auto fRemove = [&]
				{
					if (!CFile::fs_FileExists(Path, EFileAttrib_File))
						return;

					CFile::fs_MakeFileWritable(Path);
					CFile::fs_DeleteFile(Path);
				}
			;
			fRemove();
			CFile::fs_WriteStringToFile(Path, "", false);
			auto Cleanup = g_OnScopeExit / [&]
				{
					fRemove();
				}
			;
			{
				DMibTestPath("Writable");
				DMibExpectTrue(CFile::fs_IsFileWritable(CFile::fs_GetAttributes(Path)));
				DMibExpectTrue(CFile::fs_IsFileWritable(Path));
			}
			{
				DMibTestPath("ReadOnly");
				CFile::fs_MakeFileWritable(Path, false);
				DMibExpectFalse(CFile::fs_IsFileWritable(CFile::fs_GetAttributes(Path)));
				DMibExpectFalse(CFile::fs_IsFileWritable(Path));
			}
		};

		// Windows blocks deletion of a read-only file even in a writable directory.
		DMibTestSuite("Diff Copy Directory Over Read-Only File")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestDiffCopyReadOnly";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir, true);
			auto Cleanup = g_OnScopeExit / [&]
				{
					if (CFile::fs_FileExists(TestDir))
						CFile::fs_DeleteDirectoryRecursive(TestDir, true);
				}
			;

			CFile::fs_CreateDirectory(TestDir / "Source");
			CFile::fs_WriteStringToFile(TestDir / "Source/Inner.txt", "inner\n", false);
			CFile::fs_WriteStringToFile(TestDir / "Replaced", "old\n", false);
			CFile::fs_MakeFileWritable(TestDir / "Replaced", false);

			DMibExpectTrue(CFile::fs_DiffCopyFileOrDirectory(TestDir / "Source", TestDir / "Replaced", nullptr, {}, 0.0f));
			DMibExpect(CFile::fs_ReadStringFromFile(TestDir / "Replaced/Inner.txt"), ==, "inner\n");
		};

#ifdef DPlatformFamily_Windows
		DMibTestSuite("Write errors when a file is closed")
		{
			CStr File = CFile::fs_GetProgramDirectory() / "TestFile/WriteError";
			CFile::fs_CreateDirectory(CFile::fs_GetPath(File));
			CFile::fs_WriteStringToFile(File, "Test");

			// Allow the open but block the write when the cache flushes.
			HANDLE pLocked = CreateFileW
				(
					NMib::NFile::NPlatform::fg_ConvertToWindowsPathLocal(File)
					, GENERIC_READ
					, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE
					, nullptr
					, OPEN_EXISTING
					, 0
					, nullptr
				)
			;
			DMibAssertTrue(pLocked != INVALID_HANDLE_VALUE);
			DMibExpectTrue(LockFile(pLocked, 0, 0, 1024, 0));

			auto fIsReported = [](auto &&_fWrite) -> bool
				{
					try
					{
						_fWrite();
					}
					catch (CExceptionFile const &)
					{
						return true;
					}

					return false;
				}
			;
			DMibExpectTrue
				(
					fIsReported
					(
						[&]
						{
							CFile::fs_WriteStringToFile(File, "Other");
						}
					)
				)
			;
			DMibExpectTrue
				(
					fIsReported
					(
						[&]
						{
							CFile::fs_WriteFile(File, CByteVector{1, 2, 3});
						}
					)
				)
			;
			DMibExpectTrue(UnlockFile(pLocked, 0, 0, 1024, 0));

			{
				DMibTestPath("When only a newer file is copied");
				CFile::fs_WriteStringToFile(File, "Test");
				// The lock beyond the original end blocks the longer write.
				OVERLAPPED Offset{};
				Offset.Offset = 100;
				DMibExpectTrue(LockFileEx(pLocked, LOCKFILE_FAIL_IMMEDIATELY, 0, 1024, 0, &Offset));
				CByteVector Longer;
				Longer.f_SetLen(1000);
				NTime::CTime Newer = NTime::CTime::fs_NowUTC() + NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(3600.0);
				DMibExpectTrue
					(
						fIsReported
						(
							[&]
							{
								CFile::fs_CopyFileDiffDate(Longer, File, Newer, EFileAttrib_None);
							}
						)
					)
				;
			}
			CloseHandle(pLocked);
			CFile::fs_DeleteFile(File);
		};
#endif

		DMibTestSuite("Delete Recursive Keeps Link Targets Protected")
		{
			// An emulated link stores the target path in a regular file, so this test needs native symbolic links.
			if (!CFile::fs_CanCreateSymbolicLink(EFileAttrib_File, ESymbolicLinkFlag_None))
				return;

			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestDeleteRecursiveLinkTarget";
			fg_TestAddCleanupPath(TestDir);
			auto fRemove = [&]
				{
					if (CFile::fs_FileExists(TestDir))
						CFile::fs_DeleteDirectoryRecursive(TestDir, true);
				}
			;
			fRemove();
			auto Cleanup = g_OnScopeExit / [&]
				{
					fRemove();
				}
			;

			CStr Outside = TestDir / "Outside";
			CStr Tree = TestDir / "Tree";
			CFile::fs_CreateDirectory(Tree / "Directory");
			CFile::fs_WriteStringToFile(Outside, "outside\n", false);
			CFile::fs_MakeFileWritable(Outside, false);
#ifndef DPlatformFamily_Windows
			EFileAttrib Permissions
				= EFileAttrib_UserRead
				| EFileAttrib_UserWrite
				| EFileAttrib_UserExecute
				| EFileAttrib_GroupRead
				| EFileAttrib_GroupWrite
				| EFileAttrib_GroupExecute
				| EFileAttrib_EveryoneRead
				| EFileAttrib_EveryoneWrite
				| EFileAttrib_EveryoneExecute
			;
			EFileAttrib OutsidePermissions = CFile::fs_GetAttributes(Outside) & Permissions;
#endif

			CFile::fs_CreateSymbolicLink(Outside, Tree / "Link", EFileAttrib_File, ESymbolicLinkFlag_None);
			CFile::fs_CreateSymbolicLink(Outside, Tree / "Directory/Link", EFileAttrib_File, ESymbolicLinkFlag_None);
#ifdef DPlatformFamily_macOS
			// The link and its target have independent UF_IMMUTABLE flags on macOS.
			CStr ProtectedLink = Tree / "Directory/Link";
			CFile::fs_SetAttributesOnLink(ProtectedLink, CFile::fs_GetAttributesOnLink(ProtectedLink) | EFileAttrib_ReadOnly | EFileAttrib_UnixAttributesValid);
			DMibAssertTrue((CFile::fs_GetAttributesOnLink(ProtectedLink) & EFileAttrib_ReadOnly) != EFileAttrib_None);
#endif

			CFile::fs_DeleteDirectoryRecursive(Tree, true);

			DMibExpectFalse(CFile::fs_FileExists(Tree));
			DMibAssertTrue(CFile::fs_FileExists(Outside, EFileAttrib_File));
			DMibExpect(CFile::fs_ReadStringFromFile(Outside, true), ==, "outside\n");

			EFileAttrib Attributes = CFile::fs_GetAttributes(Outside);
			DMibExpectTrue((Attributes & EFileAttrib_ReadOnly) != EFileAttrib_None);
#ifndef DPlatformFamily_Windows
			DMibExpect(Attributes & Permissions, ==, OutsidePermissions);

			{
				// Both names share the same mode, so making the root writable would also change the surviving file.
				DMibTestPath("Read-only hard link as the root");
				CStr HardLinkOutside = TestDir / "HardLinkOutside";
				CStr HardLinkRoot = TestDir / "HardLinkRoot";
				CFile::fs_WriteStringToFile(HardLinkOutside, "hard link\n", false);
				CFile::fs_CreateHardLink(HardLinkOutside, HardLinkRoot);
				EFileAttrib ReadOnlyPermissions = EFileAttrib_UserRead | EFileAttrib_GroupRead | EFileAttrib_EveryoneRead;
				CFile::fs_SetAttributes(HardLinkOutside, ReadOnlyPermissions | EFileAttrib_UnixAttributesValid);
				DMibAssert(CFile::fs_GetAttributes(HardLinkRoot) & Permissions, ==, ReadOnlyPermissions);

				CFile::fs_DeleteDirectoryRecursive(HardLinkRoot, true);

				DMibExpectFalse(CFile::fs_FileExists(HardLinkRoot));
				DMibExpect(CFile::fs_GetAttributes(HardLinkOutside) & Permissions, ==, ReadOnlyPermissions);
			}
#endif

#ifdef DPlatformFamily_macOS
			{
				DMibTestPath("Protected link as the root");
				CStr RootLink = TestDir / "RootLink";
				CFile::fs_CreateSymbolicLink(Outside, RootLink, EFileAttrib_File, ESymbolicLinkFlag_None);
				CFile::fs_SetAttributesOnLink(RootLink, CFile::fs_GetAttributesOnLink(RootLink) | EFileAttrib_ReadOnly | EFileAttrib_UnixAttributesValid);

				CFile::fs_DeleteDirectoryRecursive(RootLink, true);

				DMibExpectFalse(CFile::fs_FileExists(RootLink));
				DMibExpect(CFile::fs_GetAttributes(Outside) & Permissions, ==, OutsidePermissions);
				DMibExpectTrue((CFile::fs_GetAttributes(Outside) & EFileAttrib_ReadOnly) != EFileAttrib_None);
			}
			// Root can delete entries even when the directory's write permission is removed.
			if (NSys::fg_UserManagement_GetProcessEffectiveUser() != "0")
			{
				DMibTestPath("Protected link in unwritable directory");
				CStr Locked = TestDir / "Locked";
				CStr LockedLink = Locked / "Link";
				CFile::fs_CreateDirectory(Locked);
				CFile::fs_CreateSymbolicLink(Outside, LockedLink, EFileAttrib_File, ESymbolicLinkFlag_None);
				CFile::fs_SetAttributesOnLink(LockedLink, CFile::fs_GetAttributesOnLink(LockedLink) | EFileAttrib_ReadOnly | EFileAttrib_UnixAttributesValid);
				CFile::fs_SetAttributes(Locked, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserExecute);
				auto Unlock = g_OnScopeExit / [&]
					{
						CFile::fs_SetAttributes(Locked, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
					}
				;

				DMibExpectExceptionType(CFile::fs_DeleteDirectoryRecursive(Locked, true), CExceptionFile);
				DMibExpectTrue((CFile::fs_GetAttributesOnLink(LockedLink) & EFileAttrib_ReadOnly) != EFileAttrib_None);
			}
#endif
		};

#ifndef DPlatformFamily_Windows
		DMibTestSuite("Copy With Attributes Replaces Destination Links")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyReplacesDestinationLinks";
			fg_TestAddCleanupPath(TestDir);
			auto fRemove = [&]
				{
					if (CFile::fs_FileExists(TestDir))
						CFile::fs_DeleteDirectoryRecursive(TestDir, true);
				}
			;
			fRemove();
			auto Cleanup = g_OnScopeExit / [&]
				{
					fRemove();
				}
			;

			CStr Outside = TestDir / "Outside";
			CStr Source = TestDir / "Source";
			CStr Destination = TestDir / "Destination";
			CFile::fs_CreateDirectory(Source);
			CFile::fs_CreateDirectory(Destination);
			CFile::fs_WriteStringToFile(Source / "Live.txt", "live\n", false);
			CFile::fs_WriteStringToFile(Source / "Dangling.txt", "dangling\n", false);
			CFile::fs_WriteStringToFile(Outside, "outside\n", false);
			CFile::fs_MakeFileWritable(Outside, false);
			EFileAttrib OutsideAttributes = CFile::fs_GetAttributes(Outside);

			CFile::fs_CreateSymbolicLink(Outside, Destination / "Live.txt", EFileAttrib_File, ESymbolicLinkFlag_None);
			CFile::fs_CreateSymbolicLink(TestDir / "Missing", Destination / "Dangling.txt", EFileAttrib_File, ESymbolicLinkFlag_None);
#	ifdef DPlatformFamily_macOS
			CStr ProtectedLink = Destination / "Live.txt";
			CFile::fs_SetAttributesOnLink(ProtectedLink, CFile::fs_GetAttributesOnLink(ProtectedLink) | EFileAttrib_ReadOnly | EFileAttrib_UnixAttributesValid);
			DMibAssertTrue((CFile::fs_GetAttributesOnLink(ProtectedLink) & EFileAttrib_ReadOnly) != EFileAttrib_None);
#	endif

			CFileSystemInterface_Disk DiskFileSystem;
			DiskFileSystem.f_CopyFilesWithAttribs(Source / "*", DiskFileSystem, Destination);

			for (auto &Name : {CStr("Live.txt"), CStr("Dangling.txt")})
			{
				DMibTestPath(Name);
				DMibExpect(CFile::fs_GetAttributesOnLink(Destination / Name) & EFileAttrib_Link, ==, EFileAttrib_None);
				DMibExpect(CFile::fs_ReadStringFromFile(Destination / Name, true), ==, CFile::fs_ReadStringFromFile(Source / Name, true));
			}

			DMibExpect(CFile::fs_ReadStringFromFile(Outside, true), ==, "outside\n");
			DMibExpect(CFile::fs_GetAttributes(Outside), ==, OutsideAttributes);
			DMibExpectFalse(CFile::fs_FileExists(TestDir / "Missing"));

#	ifdef DPlatformFamily_macOS
			// Root can delete entries even when the directory's write permission is removed.
			if (NSys::fg_UserManagement_GetProcessEffectiveUser() != "0")
			{
				DMibTestPath("Protected link in unwritable directory");
				CStr Locked = TestDir / "Locked";
				CStr LockedLink = Locked / "Live.txt";
				CFile::fs_CreateDirectory(Locked);
				CFile::fs_CreateSymbolicLink(Outside, LockedLink, EFileAttrib_File, ESymbolicLinkFlag_None);
				CFile::fs_SetAttributesOnLink(LockedLink, CFile::fs_GetAttributesOnLink(LockedLink) | EFileAttrib_ReadOnly | EFileAttrib_UnixAttributesValid);
				CFile::fs_SetAttributes(Locked, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserExecute);
				auto Unlock = g_OnScopeExit / [&]
					{
						CFile::fs_SetAttributes(Locked, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
					}
				;

				DMibExpectExceptionType(DiskFileSystem.f_CopyFilesWithAttribs(Source / "Live.txt", DiskFileSystem, Locked), CExceptionFile);
				DMibExpectTrue((CFile::fs_GetAttributesOnLink(LockedLink) & EFileAttrib_ReadOnly) != EFileAttrib_None);
				DMibExpect(CFile::fs_GetAttributes(Outside), ==, OutsideAttributes);
			}
#	endif
		};
#endif

		DMibTestSuite("Same As Empty File")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestSameAsEmpty";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir, true);
			auto Cleanup = g_OnScopeExit / [&]
				{
					if (CFile::fs_FileExists(TestDir))
						CFile::fs_DeleteDirectoryRecursive(TestDir, true);
				}
			;

			CFile::fs_CreateDirectory(TestDir);
			CStr EmptyFile = TestDir / "Empty";
			CFile::fs_WriteStringToFile(EmptyFile, "", false);

			NContainer::CByteVector NonEmpty;
			NonEmpty.f_Insert(uint8('a'));

			DMibExpectTrue(CFile::fs_FileIsSame(NContainer::CByteVector(), EmptyFile));
			DMibExpectTrue(CFile::fs_FileIsSame(NContainer::CSecureByteVector(), EmptyFile));
			DMibExpectFalse(CFile::fs_FileIsSame(NonEmpty, EmptyFile));
		};

		// The test runner locks each suite separately, so suites that run together need distinct directories.
		DMibTestSuite("CopyFileDiffDate Stamps The Written Data")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyFileDiffDate";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CStr Destination = TestDir / "Destination";
			CFile::fs_WriteStringToFile(Destination, "Old", false);
			CFile::fs_SetWriteTime(Destination, NTime::CTimeConvert::fs_CreateTime(2005, 01, 01, 12, 00, 00));

			// Keep the write small enough to stay in the cache. Flushing it after setting the write time could replace that time.
			NTime::CTime FileTime = NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 12, 00, 00);
			NContainer::CByteVector SourceData;
			SourceData.f_Insert((uint8 const *)"New data", 8);
			DMibExpectTrue(CFile::fs_CopyFileDiffDate(SourceData, Destination, FileTime));

			DMibExpect(CFile::fs_ReadStringFromFile(Destination, true), ==, "New data");
			NTime::CTime WriteTime = CFile::fs_GetWriteTime(Destination);
			NTime::CTimeSpan Difference = WriteTime > FileTime ? WriteTime - FileTime : FileTime - WriteTime;
			DMibExpect(Difference.f_GetSeconds(), <, int64(1));
		};

		DMibTestSuite("CopyFileDiffDate Stamps A Read-Only Copy")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyFileDiffDateReadOnly";
			CStr Destination = TestDir / "Destination";
			auto fClearReadOnly = [&]
				{
					if (CFile::fs_FileExists(Destination))
						CFile::fs_SetAttributes(Destination, CFile::fs_GetAttributes(Destination) & ~EFileAttrib_ReadOnly);
				}
			;

			if (CFile::fs_FileExists(TestDir))
			{
				fClearReadOnly();
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			}
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					fClearReadOnly();
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CFile::fs_WriteStringToFile(Destination, "Old", false);
			CFile::fs_SetWriteTime(Destination, NTime::CTimeConvert::fs_CreateTime(2005, 01, 01, 12, 00, 00));

			NTime::CTime FileTime = NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 12, 00, 00);
			NContainer::CByteVector SourceData;
			SourceData.f_Insert((uint8 const *)"New data", 8);
			DMibExpectTrue(CFile::fs_CopyFileDiffDate(SourceData, Destination, FileTime, EFileAttrib_ReadOnly));

			DMibExpect(CFile::fs_ReadStringFromFile(Destination, true), ==, "New data");
			DMibExpectTrue(CFile::fs_GetAttributes(Destination) & EFileAttrib_ReadOnly);
			NTime::CTime WriteTime = CFile::fs_GetWriteTime(Destination);
			NTime::CTimeSpan Difference = WriteTime > FileTime ? WriteTime - FileTime : FileTime - WriteTime;
			DMibExpect(Difference.f_GetSeconds(), <, int64(1));
		};

		DMibTestSuite("CopyFileDiffDate Repeats An Empty Read-Only Copy")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyFileDiffDateEmptyReadOnly";
			CStr Destination = TestDir / "Destination";
			auto fClearReadOnly = [&]
				{
					if (CFile::fs_FileExists(Destination))
						CFile::fs_SetAttributes(Destination, CFile::fs_GetAttributes(Destination) & ~EFileAttrib_ReadOnly);
				}
			;

			if (CFile::fs_FileExists(TestDir))
			{
				fClearReadOnly();
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			}
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					fClearReadOnly();
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			NTime::CTime FileTime = NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 12, 00, 00);
			NContainer::CByteVector SourceData;
			DMibExpectTrue(CFile::fs_CopyFileDiffDate(SourceData, Destination, FileTime, EFileAttrib_ReadOnly));

			bool bRepeatedCopyStamped = CFile::fs_CopyFileDiffDate(SourceData, Destination, FileTime, EFileAttrib_ReadOnly);
#ifdef DPlatformFamily_macOS
			DMibExpectFalse(bRepeatedCopyStamped);
#else
			// Linux lets the owner set the write time without write permission. Windows uses a handle with attribute access.
			DMibExpectTrue(bRepeatedCopyStamped);
#endif

			DMibExpect(CFile::fs_GetFileSize(Destination), ==, CMibFilePos(0));
			DMibExpectTrue(CFile::fs_GetAttributes(Destination) & EFileAttrib_ReadOnly);
		};

		DMibTestSuite("CopyFileDiffDate Stamps An Empty Writable Copy Within The Margin")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyFileDiffDateEmptyWithinMargin";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CStr Destination = TestDir / "Destination";
			NTime::CTime FileTime = NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 12, 00, 00);
			CFile::fs_WriteStringToFile(Destination, "", false);
			CFile::fs_SetWriteTime(Destination, FileTime - NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(1.0));

			NContainer::CByteVector SourceData;
			DMibExpectTrue(CFile::fs_CopyFileDiffDate(SourceData, Destination, FileTime));

			DMibExpect(CFile::fs_GetFileSize(Destination), ==, CMibFilePos(0));
			DMibExpect(fg_Abs(CFile::fs_GetWriteTime(Destination) - FileTime), ==, NTime::CTimeSpan::fs_Zero());
		};

		DMibTestSuite("CopyFileDiffDate Stamps An Executable Copy")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyFileDiffDateExecutable";
			CStr Destination = TestDir / "Destination";

			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			// Writing the executable flag to a Windows alternate data stream can change the file's write time.
			CFile::CSetAttributeEmulationScope EmulationScope(true);

			CFile::fs_WriteStringToFile(Destination, "Old", false);
			CFile::fs_SetWriteTime(Destination, NTime::CTimeConvert::fs_CreateTime(2005, 01, 01, 12, 00, 00));

			NTime::CTime FileTime = NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 12, 00, 00);
			NContainer::CByteVector SourceData;
			SourceData.f_Insert((uint8 const *)"New data", 8);
			DMibExpectTrue(CFile::fs_CopyFileDiffDate(SourceData, Destination, FileTime, EFileAttrib_Executable));

			DMibExpect(CFile::fs_ReadStringFromFile(Destination, true), ==, "New data");
			DMibExpectTrue(CFile::fs_GetAttributes(Destination) & EFileAttrib_Executable);
			NTime::CTime WriteTime = CFile::fs_GetWriteTime(Destination);
			NTime::CTimeSpan Difference = WriteTime > FileTime ? WriteTime - FileTime : FileTime - WriteTime;
			DMibExpect(Difference.f_GetSeconds(), <, int64(1));
		};

#ifndef DPlatformFamily_Windows
		DMibTestSuite("A file that fails to close")
		{
			CStr Path = CFile::fs_GetProgramDirectory() / "FileTestClose";

			// Other threads get the lowest free descriptor. Leave lower ones free, so that none of them reuses the one that is closed below.
			CFile File;
			{
				TCVector<int> LowerDescriptors;
				auto CloseLower = g_OnScopeExit / [&]
					{
						for (int Descriptor : LowerDescriptors)
							close(Descriptor);
					}
				;
				for (umint iDescriptor = 0; iDescriptor < 16; ++iDescriptor)
				{
					int Descriptor = open("/dev/null", O_RDONLY | O_CLOEXEC);
					if (Descriptor >= 0)
						LowerDescriptors.f_Insert(Descriptor);
				}

				File.f_Open(Path, EFileOpen_Write | EFileOpen_ShareAll);
			}

			DMibAssert(close(int(umint(File.f_GetOSFile()))), ==, 0);

			bool bReported = false;
			try
			{
				File.f_Close();
			}
			catch (CExceptionFile const &)
			{
				bReported = true;
			}
			DMibExpectTrue(bReported);
			DMibExpectFalse(File.f_IsValid());
			CFile::fs_DeleteFile(Path);
		};

		DMibTestSuite("Deleting a directory with a link to a read-only file")
		{
			CStr Root = CFile::fs_GetProgramDirectory() / "FileTestReadOnlyLink";
			CStr File = Root / "File";
			CStr Directory = Root / "Directory";
			if (CFile::fs_FileExists(Root))
				CFile::fs_DeleteDirectoryRecursive(Root, true);
			CFile::fs_CreateDirectory(Directory);
			CFile::fs_WriteStringToFile(File, "Test");
			CFile::fs_CreateSymbolicLink(File, Directory / "Link", EFileAttrib_File, ESymbolicLinkFlag_None);
#	ifdef DPlatformFamily_macOS
			CFile::fs_SetAttributes(File, CFile::fs_GetAttributes(File) | EFileAttrib_UnixAttributesValid | EFileAttrib_ReadOnly);
#	else
			chmod(File, 0444);
#	endif
			EFileAttrib Attributes = CFile::fs_GetAttributes(File);

			CFile::fs_DeleteDirectoryRecursive(Directory, true);
			DMibExpectFalse(CFile::fs_FileExists(Directory));
			DMibExpectTrue(CFile::fs_FileExists(File));
			DMibExpect(CFile::fs_GetAttributes(File), ==, Attributes);

			CFile::fs_DeleteDirectoryRecursive(Root, true);
		};

		DMibTestSuite("Mode of a link")
		{
			CStr Directory = CFile::fs_GetProgramDirectory() / "FileTestLinkMode";
			if (CFile::fs_FileExists(Directory))
				CFile::fs_DeleteDirectoryRecursive(Directory, true);
			CFile::fs_CreateDirectory(Directory);
			CStr File = Directory / "File";
			CStr Link = Directory / "Link";
			CFile::fs_WriteStringToFile(File, "Test");
			chmod(File, 0600);
			CFile::fs_CreateSymbolicLink(File, Link, EFileAttrib_File, ESymbolicLinkFlag_None);

			constexpr EFileAttrib c_Mode = EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_GroupRead;
			CFile::fs_SetAttributesOnLink(Link, c_Mode | EFileAttrib_UnixAttributesValid);
			struct stat Stats
			{
			};
			DMibExpect(lstat(Link, &Stats), ==, 0);
#	ifdef DPlatformFamily_Linux
			DMibExpect(Stats.st_mode & 0777, ==, 0777);
#	else
			DMibExpect(Stats.st_mode & 0777, ==, 0640);
#	endif
			DMibExpect(stat(File, &Stats), ==, 0);
			DMibExpect(Stats.st_mode & 0777, ==, 0600);

			constexpr EFileAttrib c_DirectoryMode = EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute;
			CFile::fs_SetUnixAttributesRecursive(Directory, c_Mode, c_DirectoryMode);
			DMibExpectFalse(CFile::fs_SetUnixAttributesRecursive(Directory, c_Mode, c_DirectoryMode));
			CFile::fs_DeleteDirectoryRecursive(Directory, true);
		};

		DMibTestSuite("Recursive permissions in a directory that can't be searched")
		{
			CStr Directory = CFile::fs_GetProgramDirectory() / "FileTestUnsearchable";
			CStr File = Directory / "File";
			CFile::fs_CreateDirectory(Directory);
			CFile::fs_WriteStringToFile(File, "Test");
			chmod(File, 0644);
			chmod(Directory, 0400);
			CFile::fs_SetUnixAttributesRecursive(Directory, EFileAttrib_None, EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
			struct stat Stats
			{
			};
			DMibExpect(stat(File, &Stats), ==, 0);
			DMibExpect(Stats.st_mode & 0777, ==, 0);

#	ifdef DPlatformFamily_macOS
			{
				DMibTestPath("Keeps the other attributes when they are the same");
				chmod(File, 0600);
				chflags(File, UF_HIDDEN);
				chmod(Directory, 0400);
				CFile::fs_SetUnixAttributesRecursive(Directory, EFileAttrib_UserRead | EFileAttrib_UserWrite, EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
				DMibExpectTrue((CFile::fs_GetAttributes(File) & EFileAttrib_Hidden) != 0);
			}
#	endif
			CFile::fs_DeleteDirectoryRecursive(Directory, true);
		};

#	ifdef DPlatformFamily_macOS
		DMibTestSuite("Recursive ownership with another spelling of the owner")
		{
			CStr File = CFile::fs_GetProgramDirectory() / "FileTestOwnerSpelling";
			CFile::fs_WriteStringToFile(File, "Test");
			CStr Owner = CFile::fs_GetOwner(File);
			CStr Spelling = Owner.f_UpperCase();
			if (Spelling != Owner)
			{
				DMibExpect(chmod(File, 04755), ==, 0);
				DMibExpectTrue(CFile::fs_SetOwnerRecursive(File, Spelling));
				DMibExpect(CFile::fs_GetOwner(File), ==, Owner);
				// An unprivileged chown can clear setuid even when the owner stays the same.
				if (geteuid() != 0)
				{
					struct stat Stat
					{
					};
					DMibExpect(stat(File, &Stat), ==, 0);
					DMibExpect(uint32(Stat.st_mode & 07777), ==, 0755u);
				}
			}
			CFile::fs_DeleteFile(File);
		};

		DMibTestSuite("Delete a locked link to a file that isn't locked")
		{
			CStr Directory = CFile::fs_GetProgramDirectory() / "FileTestLockedLink";
			CStr File = Directory / "File";
			CStr Link = Directory / "Link";
			CFile::fs_CreateDirectory(Directory);
			CFile::fs_WriteStringToFile(File, "Test");
			CFile::fs_CreateSymbolicLink(File, Link, EFileAttrib_File, ESymbolicLinkFlag_None);
			DMibExpect(lchflags(Link, UF_IMMUTABLE), ==, 0);

			CFile::fs_DeleteDirectoryRecursive(Directory, true);
			DMibExpectFalse(CFile::fs_FileExists(Directory));
		};
#	endif

		// Hard links share permissions, and CFile's ordinary attribute operations follow symbolic links.
		DMibTestSuite("Diff Copy Delete Keeps Attributes")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestDiffCopyLinkTarget";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir, true);
			CFile::fs_CreateDirectory(TestDir);
			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir, true);
				}
			;

			EFileAttrib Permissions
				= EFileAttrib_UserRead
				| EFileAttrib_UserWrite
				| EFileAttrib_UserExecute
				| EFileAttrib_GroupRead
				| EFileAttrib_GroupWrite
				| EFileAttrib_GroupExecute
				| EFileAttrib_EveryoneRead
				| EFileAttrib_EveryoneWrite
				| EFileAttrib_EveryoneExecute
			;
			EFileAttrib ReadOnly = EFileAttrib_UserRead | EFileAttrib_GroupRead | EFileAttrib_EveryoneRead;
			CFile::fs_WriteStringToFile(TestDir / "Target", "target\n", false);
			CFile::fs_SetAttributes(TestDir / "Target", ReadOnly | EFileAttrib_UnixAttributesValid);
			auto fTargetPermissions = [&]
				{
					return CFile::fs_GetAttributes(TestDir / "Target") & Permissions;
				}
			;
			DMibExpect(fTargetPermissions(), ==, ReadOnly);

			{
				DMibTestPath("Link over link");
				CFile::fs_WriteStringToFile(TestDir / "NewTarget", "new\n", false);
				CFile::fs_CreateSymbolicLink(TestDir / "NewTarget", TestDir / "SourceLink", EFileAttrib_File, ESymbolicLinkFlag_Relative);
				CFile::fs_CreateSymbolicLink(TestDir / "Target", TestDir / "DestinationLink", EFileAttrib_File, ESymbolicLinkFlag_Relative);

				DMibExpectTrue(CFile::fs_DiffCopyFileOrDirectory(TestDir / "SourceLink", TestDir / "DestinationLink", nullptr, {}, 0.0f));
				DMibExpect(fTargetPermissions(), ==, ReadOnly);
				DMibExpect(CFile::fs_ReadStringFromFile(TestDir / "DestinationLink"), ==, "new\n");
			}
			{
				DMibTestPath("Directory over link");
				CFile::fs_CreateDirectory(TestDir / "Source");
				CFile::fs_WriteStringToFile(TestDir / "Source/Inner.txt", "inner\n", false);
				CFile::fs_CreateSymbolicLink(TestDir / "Target", TestDir / "ReplacedLink", EFileAttrib_File, ESymbolicLinkFlag_Relative);

				DMibExpectTrue(CFile::fs_DiffCopyFileOrDirectory(TestDir / "Source", TestDir / "ReplacedLink", nullptr, {}, 0.0f));
				DMibExpect(fTargetPermissions(), ==, ReadOnly);
				DMibExpect(CFile::fs_ReadStringFromFile(TestDir / "ReplacedLink/Inner.txt"), ==, "inner\n");
			}
			{
				DMibTestPath("Directory over hard link");
				CFile::fs_CreateHardLink(TestDir / "Target", TestDir / "HardLink");

				DMibExpectTrue(CFile::fs_DiffCopyFileOrDirectory(TestDir / "Source", TestDir / "HardLink", nullptr, {}, 0.0f));
				DMibExpect(fTargetPermissions(), ==, ReadOnly);
				DMibExpect(CFile::fs_ReadStringFromFile(TestDir / "HardLink/Inner.txt"), ==, "inner\n");
			}
			// Root can delete entries even when the directory's write permission is removed.
			if (NSys::fg_UserManagement_GetProcessEffectiveUser() != "0")
			{
				DMibTestPath("Directory over file in unwritable directory");
				CStr Locked = TestDir / "Locked";
				CFile::fs_CreateDirectory(Locked);
				CFile::fs_WriteStringToFile(Locked / "Replaced", "old\n", false);
				CFile::fs_SetAttributes(Locked / "Replaced", ReadOnly | EFileAttrib_UnixAttributesValid);
				// Making Protected read-only sets the immutable flag on macOS, exercising the retry and restore path.
				CFile::fs_WriteStringToFile(Locked / "Protected", "old\n", false);
				CFile::fs_MakeFileWritable(Locked / "Protected", false);
				CFile::fs_SetAttributes(Locked, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserExecute);
				auto Unlock = g_OnScopeExit / [&]
					{
						CFile::fs_SetAttributes(Locked, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
					}
				;

				DMibExpectExceptionType(CFile::fs_DiffCopyFileOrDirectory(TestDir / "Source", Locked / "Replaced", nullptr, {}, 0.0f), CExceptionFile);
				DMibExpect(CFile::fs_GetAttributes(Locked / "Replaced") & Permissions, ==, ReadOnly);

				DMibExpectExceptionType(CFile::fs_DiffCopyFileOrDirectory(TestDir / "Source", Locked / "Protected", nullptr, {}, 0.0f), CExceptionFile);
				DMibExpectTrue((CFile::fs_GetAttributes(Locked / "Protected") & EFileAttrib_ReadOnly) != EFileAttrib_None);
			}
		};

		DMibTestSuite("Duplicate Permissions")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestDuplicatePermissions";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CStr SourceFile = TestDir + "/Source";
			CStr DestFile = TestDir + "/Duplicate";
			CFile::fs_WriteStringToFile(SourceFile, "Duplicate permissions content");

			// Use permission bits that the default umask would strip if the mode were not copied.
			mode_t Mode = 0766;
			DMibTest(DMibExpr(chmod(SourceFile, Mode)) == DMibExpr(0));

#	ifdef DPlatformFamily_Linux
			// Backdating distinguishes a copied timestamp from a fresh-file timestamp. User xattrs may be unsupported.
			bool bXattrSupported = setxattr(SourceFile, "user.malterlib.test", "x", 1, 0) == 0;
			if (!bXattrSupported)
				DMibTest(DMibExpr(errno == ENOTSUP || errno == EOPNOTSUPP) == DMibExpr(true));

			struct timespec BackdatedTimes[2] = {{1000000000, 0}, {1000000000, 0}};
			DMibTest(DMibExpr(utimensat(AT_FDCWD, SourceFile, BackdatedTimes, 0)) == DMibExpr(0));
#	endif

			struct stat SourceStat;
			DMibTest(DMibExpr(stat(SourceFile, &SourceStat)) == DMibExpr(0));

			mode_t PreviousUmask = umask(022);
			auto UmaskRestore = g_OnScopeExit / [&]
				{
					umask(PreviousUmask);
				}
			;

			bool bDuplicated = CFile::fs_TryDuplicateFile(SourceFile, DestFile);

			if (bDuplicated)
			{
				struct stat DestStat;
				DMibTest(DMibExpr(stat(DestFile, &DestStat)) == DMibExpr(0));
				DMibTest(DMibExpr(umint(DestStat.st_mode & 07777)) == DMibExpr(umint(Mode)));

#	ifdef DPlatformFamily_Linux
				if (bXattrSupported)
				{
					char XattrValue[2] = {};
					DMibExpect(smint(getxattr(DestFile, "user.malterlib.test", XattrValue, sizeof(XattrValue))), ==, smint(1));
				}
				DMibExpect(smint(DestStat.st_mtim.tv_sec), ==, smint(SourceStat.st_mtim.tv_sec));
#	endif
			}
		};

		DMibTestSuite("Copy Diff Permissions")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyDiffPermissions";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			{
				DMibTestPath("Default mode");

				CStr SourceFile = TestDir + "/Source";
				CStr DestFile = TestDir + "/Dest";
				CFile::fs_WriteStringToFile(SourceFile, "Copy diff permissions content");
				DMibTest(DMibExpr(chmod(SourceFile, 0666)) == DMibExpr(0));

				mode_t PreviousUmask = umask(022);
				auto UmaskRestore = g_OnScopeExit / [&]
					{
						umask(PreviousUmask);
					}
				;
				CFile::fs_CopyFileDiff(SourceFile, DestFile, true);

				struct stat DestStat;
				DMibTest(DMibExpr(stat(DestFile, &DestStat)) == DMibExpr(0));
				DMibExpect(umint(DestStat.st_mode & 07777), ==, umint(0644));
			}

			{
				DMibTestPath("Executable");

				CStr SourceFile = TestDir + "/SourceExec";
				CStr DestFile = TestDir + "/DestExec";
				CFile::fs_WriteStringToFile(SourceFile, "Executable content");
				DMibTest(DMibExpr(chmod(SourceFile, 0777)) == DMibExpr(0));

				mode_t PreviousUmask = umask(022);
				auto UmaskRestore = g_OnScopeExit / [&]
					{
						umask(PreviousUmask);
					}
				;
				CFile::fs_CopyFileDiff(SourceFile, DestFile, true);

				struct stat DestStat;
				DMibTest(DMibExpr(stat(DestFile, &DestStat)) == DMibExpr(0));
				DMibExpect(umint(DestStat.st_mode & 07777), ==, umint(0755));
			}

			{
				DMibTestPath("Setuid");

				CStr SourceFile = TestDir + "/SourceSetuid";
				CStr DestFile = TestDir + "/DestSetuid";
				CFile::fs_WriteStringToFile(SourceFile, "Setuid content");
				DMibTest(DMibExpr(chmod(SourceFile, 04755)) == DMibExpr(0));

				mode_t PreviousUmask = umask(022);
				auto UmaskRestore = g_OnScopeExit / [&]
					{
						umask(PreviousUmask);
					}
				;
				CFile::fs_CopyFileDiff(SourceFile, DestFile, true);

				struct stat DestStat;
				DMibTest(DMibExpr(stat(DestFile, &DestStat)) == DMibExpr(0));
				DMibExpect(umint(DestStat.st_mode & 07777), ==, umint(0755));
			}

#	ifdef DPlatformFamily_macOS
			{
				DMibTestPath("Extended attributes");

				CStr SourceFile = TestDir + "/SourceXattr";
				CStr DestFile = TestDir + "/DestXattr";
				CFile::fs_WriteStringToFile(SourceFile, "Xattr content");
				DMibTest(DMibExpr(setxattr(SourceFile, "com.malterlib.test", "x", 1, 0, 0)) == DMibExpr(0));

				mode_t PreviousUmask = umask(022);
				auto UmaskRestore = g_OnScopeExit / [&]
					{
						umask(PreviousUmask);
					}
				;
				CFile::fs_CopyFileDiff(SourceFile, DestFile, true);

				DMibExpect(smint(listxattr(DestFile, nullptr, 0, XATTR_NOFOLLOW)), ==, smint(0));
			}
#	endif
		};

#	ifdef DPlatformFamily_Linux
		DMibTestSuite("Copy Permissions Umask")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCopyPermissionsUmask";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CStr SourceFile = TestDir + "/Source";
			CStr DestFile = TestDir + "/Dest";
			CFile::fs_WriteStringToFile(SourceFile, "Copy umask content");
			DMibTest(DMibExpr(chmod(SourceFile, 0666)) == DMibExpr(0));

			mode_t PreviousUmask = umask(077);
			auto UmaskRestore = g_OnScopeExit / [&]
				{
					umask(PreviousUmask);
				}
			;
			CFile::fs_CopyFile(SourceFile, DestFile);

			struct stat DestStat;
			DMibTest(DMibExpr(stat(DestFile, &DestStat)) == DMibExpr(0));
			DMibExpect(umint(DestStat.st_mode & 07777), ==, umint(0644));
		};
#	endif

#	ifndef DPlatformFamily_Windows
		DMibTestSuite("Clone Refuses Fifo")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCloneFifo";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			// Without a writer, a blocking open of this FIFO would hang.
			CStr Fifo = TestDir + "/Fifo";
			DMibTest(DMibExpr(mkfifo(Fifo, 0600)) == DMibExpr(0));

			DMibExpectTrue(!CFile::fs_TryCloneFileData(Fifo, TestDir + "/Clone"));
			DMibExpectTrue(!CFile::fs_FileExists(TestDir + "/Clone"));
		};

		DMibTestSuite("Close Reports Failed Flush")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCloseFailedFlush";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CStr FilePath = TestDir / "File";
			CFile::fs_WriteStringToFile(FilePath, "", false);

			// The write fits in the cache. Swapping in a read-only descriptor makes the flush fail when CFile writes the cached bytes.
			auto fOpenUnflushable = [&](CFile &o_File)
				{
					o_File.f_Open(FilePath, EFileOpen_Write | EFileOpen_ShareAll);
					o_File.f_Write("Data", 4);

					int ReadOnly = open(FilePath, O_RDONLY | O_CLOEXEC);
					DMibAssert(ReadOnly, >=, 0);
					auto CloseReadOnly = g_OnScopeExit / [&]
						{
							close(ReadOnly);
						}
					;
					DMibAssert(dup2(ReadOnly, int(umint(o_File.f_GetOSFile()))), >=, 0);
				}
			;

			{
				DMibTestPath("Close throws");

				CFile File;
				fOpenUnflushable(File);
				DMibExpectExceptionType(File.f_Close(), CExceptionFile);
				DMibExpectFalse(File.f_IsValid());
			}

			{
				DMibTestPath("Destructor swallows");

				CFile File;
				fOpenUnflushable(File);
			}

			{
				DMibTestPath("Write helper throws");

				// The helper buffers the data, so the final flush is the first write that would exceed the zero-byte limit.
				// Ignore SIGXFSZ so the test can observe the write error.
				struct sigaction IgnoreFileSizeSignal = {};
				IgnoreFileSizeSignal.sa_handler = SIG_IGN;
				struct sigaction PreviousFileSizeSignal = {};
				DMibAssert(sigaction(SIGXFSZ, &IgnoreFileSizeSignal, &PreviousFileSizeSignal), ==, 0);
				auto RestoreFileSizeSignal = g_OnScopeExit / [&]
					{
						DMibExpect(sigaction(SIGXFSZ, &PreviousFileSizeSignal, nullptr), ==, 0);
					}
				;

				struct rlimit PreviousFileSizeLimit = {};
				DMibAssert(getrlimit(RLIMIT_FSIZE, &PreviousFileSizeLimit), ==, 0);

				// A zero file size limit also blocks writes to a test log redirected to a file. Restore the limit before reporting the result.
				bool bThrewFileException = false;
				int SetLimitResult = 0;
				int RestoreLimitResult = 0;
				{
					struct rlimit FileSizeLimit = PreviousFileSizeLimit;
					FileSizeLimit.rlim_cur = 0;
					SetLimitResult = setrlimit(RLIMIT_FSIZE, &FileSizeLimit);
					auto RestoreFileSizeLimit = g_OnScopeExit / [&]
						{
							RestoreLimitResult = setrlimit(RLIMIT_FSIZE, &PreviousFileSizeLimit);
						}
					;

					if (SetLimitResult == 0)
					{
						try
						{
							CFile::fs_WriteStringToFile(FilePath, "Data", false);
						}
						catch (CExceptionFile const &)
						{
							bThrewFileException = true;
						}
					}
				}

				DMibAssert(SetLimitResult, ==, 0);
				DMibExpect(RestoreLimitResult, ==, 0);
				DMibExpectTrue(bThrewFileException);
			}

			{
				DMibTestPath("Cache reset after failed close");

				CFile File;
				fOpenUnflushable(File);
				DMibExpectExceptionType(File.f_Close(), CExceptionFile);
				File.f_SetCacheSize(4096);
				DMibExpectFalse(File.f_IsValid());
			}

			DMibExpect(CFile::fs_GetFileSize(FilePath), ==, CMibFilePos(0));
		};

		DMibTestSuite("Create Directory With Attributes")
		{
			mode_t PreviousUmask = umask(022);
			auto UmaskRestore = g_OnScopeExit / [&]
				{
					umask(PreviousUmask);
				}
			;

			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCreateDirectoryAttributes";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			auto fCheckModes = [&](CStr const &_Root, umint _Mask, umint _ParentMode, umint _Mode)
				{
					for (auto &Path : {_Root, _Root / "Nested", _Root / "Nested" / "Directory"})
					{
						DMibTestPath(CFile::fs_MakePathRelative(Path, TestDir));
						struct stat Stats;
						DMibAssert(stat(Path, &Stats), ==, 0);
						DMibExpect(umint(Stats.st_mode & _Mask), ==, Path.f_EndsWith("/Directory") ? _Mode : _ParentMode);
					}
				}
			;

			constexpr EFileAttrib c_OwnerOnly = EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute;

			DMibTestCategory("OwnerOnly")
			{
				CStr Root = TestDir / "OwnerOnly";
				CFile::fs_CreateDirectory(Root / "Nested" / "Directory", c_OwnerOnly, c_OwnerOnly);
				fCheckModes(Root, 0777, 0700, 0700);
			};

			DMibTestCategory("NoUnixAttributes")
			{
				CStr Root = TestDir / "NoUnixAttributes";
				CFile::fs_CreateDirectory(Root / "Nested" / "Directory", EFileAttrib_None, EFileAttrib_None);
				fCheckModes(Root, 0777, 0755, 0755);
			};

			DMibTestCategory("ParentAttributes")
			{
				CStr Root = TestDir / "ParentAttributes";
				CFile::fs_CreateDirectory(Root / "Nested" / "Directory", c_OwnerOnly | EFileAttrib_GroupRead | EFileAttrib_GroupExecute, c_OwnerOnly);
				fCheckModes(Root, 0777, 0700, 0750);
			};

			DMibTestCategory("NotWritableByOwner")
			{
				CStr Root = TestDir / "NotWritableByOwner";
				CFile::fs_CreateDirectory(Root / "Nested" / "Directory", EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserExecute, c_OwnerOnly);
				fCheckModes(Root, 0777, 0700, 0500);
			};

			DMibTestCategory("ParentNotWritableByOwner")
			{
				CStr Root = TestDir / "ParentNotWritableByOwner";
				DMibExpectExceptionType
					(
						CFile::fs_CreateDirectory(Root / "Nested" / "Directory", c_OwnerOnly, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserExecute)
						, CExceptionFile
					)
				;
				DMibExpectFalse(CFile::fs_FileExists(Root));
			};
		};
#	endif

#	ifdef DPlatformFamily_macOS
		DMibTestSuite("Compressed Source")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCompressedSource";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			CStr PlainFile = TestDir + "/Plain";
			CStr SourceFile = TestDir + "/Source";
			CStr Content;
			for (umint iRepetition = 0; iRepetition < 4096; ++iRepetition)
				Content += "compressible content ";
			CFile::fs_WriteStringToFile(PlainFile, Content);

			// Compressed logical bytes may live in decmpfs metadata. Skip if compression is unavailable.
			CStr Command = CStr::CFormat("/usr/bin/ditto --hfsCompression '{}' '{}'") << PlainFile << SourceFile;
			if (system(Command) != 0)
				return;

			struct stat SourceStat;
			DMibTest(DMibExpr(stat(SourceFile, &SourceStat)) == DMibExpr(0));
			if (!(SourceStat.st_flags & UF_COMPRESSED))
				return;

			{
				DMibTestPath("Clone refuses");

				DMibExpectTrue(!CFile::fs_TryCloneFileData(SourceFile, TestDir + "/Clone"));
			}

			{
				DMibTestPath("Diff copy delivers content");

				CStr DestFile = TestDir + "/Dest";
				CFile::fs_CopyFileDiff(SourceFile, DestFile, true);
				DMibExpectTrue(CFile::fs_ReadStringFromFile(DestFile) == Content);
			}
		};
#	endif
#endif

#ifdef DPlatformFamily_Windows
		DMibTestSuite("Create Directory With Attributes")
		{
			CStr TestDir = CFile::fs_GetProgramDirectory() / "FileTestCreateDirectoryAttributes";
			if (CFile::fs_FileExists(TestDir))
				CFile::fs_DeleteDirectoryRecursive(TestDir);
			CFile::fs_CreateDirectory(TestDir);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(TestDir);
				}
			;

			constexpr EFileAttrib c_Owner = EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute;
			constexpr EFileAttrib c_Group = c_Owner | EFileAttrib_GroupRead | EFileAttrib_GroupExecute;

			CStr Root = TestDir / "Root";
			CFile::fs_CreateDirectory(Root / "Nested" / "Directory", EFileAttrib_UnixAttributesValid | c_Group, EFileAttrib_UnixAttributesValid | c_Owner);
			for (auto &Path : {Root, Root / "Nested", Root / "Nested" / "Directory"})
			{
				DMibTestPath(CFile::fs_MakePathRelative(Path, TestDir));
				DMibExpect(CFile::fs_GetAttributes(Path) & EFileAttrib_AllUnixPermissions, ==, Path.f_EndsWith("/Directory") ? c_Group : c_Owner);
			}

			DMibExpectExceptionType
				(
					CFile::fs_CreateDirectory(TestDir / "Refused" / "Directory", EFileAttrib_UnixAttributesValid | c_Owner, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead)
					, CExceptionFile
				)
			;
			DMibExpectFalse(CFile::fs_FileExists(TestDir / "Refused"));
		};
#endif

		DMibTestCategory("Ownership")
		{
			DMibTestSuite("Get Ownership")
			{
#ifdef DPlatformFamily_macOS
				DMibTest(DMibExpr(CFile::fs_GetOwner("/dev")) == DMibExpr("root"));
				DMibTest(DMibExpr(CFile::fs_GetGroup("/dev")) == DMibExpr("wheel"));
				DMibTest(DMibExpr(TCThrowsException<NMib::NException::CException>()) == DMibLExpr(CFile::fs_GetOwner("/_HansoftPathThatDoesNotExist")));
				DMibTest(DMibExpr(TCThrowsException<NMib::NException::CException>()) == DMibLExpr(CFile::fs_GetGroup("/_HansoftPathThatDoesNotExist")));
#endif
			};

			DMibTestSuite(CTestCategory("Set Ownership") << CTestGroup("Manual"))
			{
				CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestSetOwnership";

				CStr TestFileName = RootPath + "/MalterlibSetOwnershipTestFile";
				CStr TestDirectory = RootPath + "/TestDirectory";
				CStr TestDirectoryFile = TestDirectory + "/MalterlibSetOwnershipTestFile";
				CStr TestDirectoryLink = TestDirectory + "/MalterlibSetOwnershipTestLink";
				CStr TestDirectoryDirectoryLink = TestDirectory + "/MalterlibSetOwnershipTestDirectoryLink";

				if (CFile::fs_FileExists(TestDirectoryDirectoryLink))
					CFile::fs_DeleteFile(TestDirectoryDirectoryLink);
				if (CFile::fs_FileExists(TestDirectoryLink))
					CFile::fs_DeleteFile(TestDirectoryLink);
				if (CFile::fs_FileExists(TestDirectoryFile))
					CFile::fs_DeleteFile(TestDirectoryFile);
				if (CFile::fs_FileExists(TestDirectory))
					CFile::fs_DeleteDirectory(TestDirectory);

#ifdef DPlatformFamily_macOS
				{
					DMibTestPath("Non-Existant");
					DMibTest(DMibExpr(TCThrowsException<NMib::NException::CException>()) == DMibLExpr(CFile::fs_SetOwner("/_HansoftPathThatDoesNotExist", "root")));
					DMibTest(DMibExpr(TCThrowsException<NMib::NException::CException>()) == DMibLExpr(CFile::fs_SetGroup("/_HansoftPathThatDoesNotExist", "wheel")));
					DMibTest(DMibExpr(TCThrowsException<NMib::NException::CException>()) == DMibLExpr(CFile::fs_SetOwner("/dev", "NonExistingHansoftMalterlibTestUser")));
					DMibTest(DMibExpr(TCThrowsException<NMib::NException::CException>()) == DMibLExpr(CFile::fs_SetGroup("/dev", "NonExistingHansoftMalterlibTestUser")));
				}

				{
					CFile File;
					File.f_Open(TestFileName, EFileOpen_Write | EFileOpen_ShareAll);
					File.f_Write("Testing", 7);
					File.f_Close();
				}

				{
					DMibTestPath("File");
					DMibTest(DMibExpr(TCThrowsException<>()) == DMibLExpr(CFile::fs_SetOwner(TestFileName, "nobody")));
					DMibTest(DMibExpr(CFile::fs_GetOwner(TestFileName)) == DMibExpr("nobody"));
					DMibTest(DMibExpr(TCThrowsException<>()) == DMibLExpr(CFile::fs_SetGroup(TestFileName, "nobody")));
					DMibTest(DMibExpr(CFile::fs_GetGroup(TestFileName)) == DMibExpr("nobody"));
				}

				{
					DMibTestPath("Recursive on File");
					DMibTest(DMibExpr(TCThrowsException<>()) == DMibLExpr(CFile::fs_SetOwnerRecursive(TestFileName, "root")));
					DMibTest(DMibExpr(CFile::fs_GetOwner(TestFileName)) == DMibExpr("root"));
					DMibTest(DMibExpr(TCThrowsException<>()) == DMibLExpr(CFile::fs_SetGroup(TestFileName, "wheel")));
					DMibTest(DMibExpr(CFile::fs_GetGroup(TestFileName)) == DMibExpr("wheel"));
				}

				{
					CFile::fs_DeleteFile(TestFileName);
				}

				{
					CFile::fs_CreateDirectory(TestDirectory);
					CFile File;
					File.f_Open(TestDirectoryFile, EFileOpen_Write | EFileOpen_ShareAll);
					File.f_Write("Testing", 7);
					File.f_Close();
					CFile::fs_CreateSymbolicLink(TestDirectoryFile, TestDirectoryLink, EFileAttrib_File, ESymbolicLinkFlag_None);

					DMibTest((DMibExpr(CFile::fs_GetAttributes(TestDirectoryLink)) & DMibExpr(EFileAttrib_File)) == DMibExpr(EFileAttrib_File));
					DMibTest((DMibExpr(CFile::fs_GetAttributes(TestDirectoryLink)) & DMibExpr(EFileAttrib_Directory)) == DMibExpr(EFileAttrib_None));
					DMibTest((DMibExpr(CFile::fs_GetAttributes(TestDirectoryLink)) & DMibExpr(EFileAttrib_Link)) == DMibExpr(EFileAttrib_Link));
				}
				{
					CFile::fs_CreateSymbolicLink("..", TestDirectoryDirectoryLink, EFileAttrib_Directory, ESymbolicLinkFlag_Relative);

					DMibTest((DMibExpr(CFile::fs_GetAttributes(TestDirectoryDirectoryLink)) & DMibExpr(EFileAttrib_File)) == DMibExpr(EFileAttrib_None));
					DMibTest((DMibExpr(CFile::fs_GetAttributes(TestDirectoryDirectoryLink)) & DMibExpr(EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Directory));
					DMibTest((DMibExpr(CFile::fs_GetAttributes(TestDirectoryDirectoryLink)) & DMibExpr(EFileAttrib_Link)) == DMibExpr(EFileAttrib_Link));
				}

				{
					DMibTestPath("Recursive on Directory");
					DMibTest(DMibExpr(TCThrowsException<>()) == DMibLExpr(CFile::fs_SetOwnerRecursive(TestDirectoryLink, "nobody", true)));
					DMibTest(DMibExpr(CFile::fs_GetOwner(TestDirectoryFile)) == DMibExpr("nobody"));
					DMibTest(DMibExpr(TCThrowsException<>()) == DMibLExpr(CFile::fs_SetGroupRecursive(TestDirectoryLink, "nobody", true)));
					DMibTest(DMibExpr(CFile::fs_GetGroup(TestDirectoryFile)) == DMibExpr("nobody"));
				}

				{
					CFile::fs_DeleteFile(TestDirectoryDirectoryLink);
					CFile::fs_DeleteFile(TestDirectoryLink);
					CFile::fs_DeleteFile(TestDirectoryFile);
					CFile::fs_DeleteDirectory(TestDirectory);
				}
#endif
			};
		};

		DMibTestSuite("LockFile_NormalFile")
		{
			if (!UnprotectedFolder.f_IsEmpty())
			{
				{
					CLockFile LockFile(UnprotectedFolder + "/TestLockFile");

					DMibTest(DMibExpr(LockFile.f_Lock()) == DMibExpr(CLockFile::ELockResult_Locked));

					// Ideally we spawn another process to verify the lock here.

					LockFile.f_Unlock();
				}
			}
		};
		DMibTestSuite("LockFile_ProtectedFile")
		{
			if (!ProtectedFolder.f_IsEmpty())
			{
				{
					CLockFile LockFile(ProtectedFolder + "/TestLockFile");

					DMibTest(DMibExpr(LockFile.f_Lock()) == DMibExpr(CLockFile::ELockResult_NoAccess));

					LockFile.f_Unlock();
				}
			}
		};
		DMibTestSuite("LockFile_DirectoryLock")
		{
			if (!UnprotectedFolder.f_IsEmpty())
			{
				CStr LockDir = UnprotectedFolder + "/LockDir";

				if (!CFile::fs_FileExists(LockDir, EFileAttrib_Directory))
					CFile::fs_CreateDirectory(LockDir);

				CLockFile LockFile(LockDir, EFileOpen_Write | EFileOpen_Directory);

				DMibTest(DMibExpr(LockFile.f_Lock()) == DMibExpr(CLockFile::ELockResult_Locked));

				// Ideally we spawn another process to verify the lock here.

				LockFile.f_Unlock();
			}
		};

		DMibTestSuite(CTestCategory("LockFile_Timing") << CTestGroup("Performance"))
		{
			CStr TestDir = fg_CreateOwnTestDirectory("FileTestLockTiming");

			CFile::fs_CreateDirectory(TestDir / "Directory");

			DMibTestCategory("FailsPromptly")
			{
				CLockFile LockFile(TestDir / "Directory");

				NTime::CStopwatch Stopwatch(true);

				CLockFile::ELockResult Result = LockFile.f_Lock(10.0);

				fp64 Seconds = Stopwatch.f_GetTime();

				LockFile.f_Unlock();

				DMibExpect(umint(Result), ==, umint(CLockFile::ELockResult_NoAccess));
				DMibExpect(Seconds, <, 5.0);
			};

			DMibTestCategory("WaitsForTimeout")
			{
				CLockFile Held(TestDir / "Held");

				DMibAssert(umint(Held.f_Lock()), ==, umint(CLockFile::ELockResult_Locked));

				CLockFile Waiting(TestDir / "Held");

				NTime::CStopwatch Stopwatch(true);

				CLockFile::ELockResult Result = Waiting.f_Lock(0.3);

				fp64 Seconds = Stopwatch.f_GetTime();

				Waiting.f_Unlock();
				Held.f_Unlock();

				DMibExpect(umint(Result), ==, umint(CLockFile::ELockResult_TimedOut));
				DMibExpect(Seconds, >=, 0.25);
				DMibExpect(Seconds, <, 5.0);
			};

			CFile::fs_DeleteDirectoryRecursive(TestDir, true);
		};

		DMibTestSuite("LockFile_OpenFailures")
		{
			CStr TestDir = fg_CreateOwnTestDirectory("FileTestLockOpenFailures");

			CFile::fs_CreateDirectory(TestDir / "Directory");

			DMibTestCategory("HeldByAnother")
			{
				CLockFile Held(TestDir / "Held");

				DMibAssert(umint(Held.f_Lock()), ==, umint(CLockFile::ELockResult_Locked));

				CLockFile Waiting(TestDir / "Held");

				DMibTestCategory("Timeout")
				{
					DMibExpect(umint(Waiting.f_Lock(0.3)), ==, umint(CLockFile::ELockResult_TimedOut));
				};

				DMibTestCategory("Handover")
				{
					// An empty error on success means the waiter missed the conflict. Retry in case the release thread
					// ran before the first lock attempt.
					CStr Error;

					for (umint iTry = 0; iTry < 3 && Error.f_IsEmpty(); ++iTry)
					{
						DMibTestPath("Try{}"_f << iTry);

						if (iTry)
						{
							Waiting.f_Unlock();
							DMibAssert(umint(Held.f_Lock(0.0)), ==, umint(CLockFile::ELockResult_Locked));
						}

						NStorage::TCUniquePointer<NThread::CThreadObject> pRelease = NThread::CThreadObject::fs_StartThread
							(
								[&](NThread::CThreadObject *_pThread) -> aint
								{
									NSys::fg_Thread_Sleep(1.0);
									Held.f_Unlock();

									return 0;
								}
								, "Lock release"
							)
						;

						DMibExpect(umint(Waiting.f_Lock(10.0, &Error)), ==, umint(CLockFile::ELockResult_Locked));

						pRelease.f_Clear();
					}
				};
			};

			DMibTestCategory("DirectoryAtPath")
			{
				CLockFile LockFile(TestDir / "Directory");

				DMibExpect(umint(LockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_NoAccess));
			};

			DMibTestCategory("DirectoryAtPathDontCreate")
			{
				CLockFile LockFile(TestDir / "Directory", EFileOpen_Write | EFileOpen_DontCreate);

				DMibExpect(umint(LockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_NoAccess));
			};

			DMibTestCategory("MissingDirectoryLock")
			{
				CLockFile LockFile(TestDir / "MissingDirectory", EFileOpen_Write | EFileOpen_Directory);

				DMibExpect(umint(LockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_DoesNotExist));
			};

			DMibTestCategory("MissingDontCreate")
			{
				CLockFile LockFile(TestDir / "Missing", EFileOpen_Write | EFileOpen_DontCreate);

				CStr Error = "Stale";

				DMibExpect(umint(LockFile.f_Lock(10.0, &Error)), ==, umint(CLockFile::ELockResult_DoesNotExist));
				DMibExpect(Error, ==, CStr("Could not resolve the lock file path or its parent directory"));
			};

			CFile::fs_DeleteDirectoryRecursive(TestDir, true);
		};

#ifndef DPlatformFamily_Windows
		DMibTestSuite("LockFile_WriteOnlyDirectory")
		{
			// Root can bypass the restriction on listing this directory.
			if (NSys::fg_UserManagement_GetProcessEffectiveUser() == "0")
				return;

			CStr LockDir = fg_CreateOwnTestDirectory("FileTestLockWriteOnlyDir");

			// Recursive removal needs permission to list the directory, even if an assertion fails.
			auto fRemoveLockDirectory = [&]
				{
					if (!CFile::fs_FileExists(LockDir))
						return;

					CFile::fs_SetAttributes(LockDir, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
					CFile::fs_DeleteDirectoryRecursive(LockDir, true);
				}
			;

			auto RemoveLockDirectoryOnException = g_OnScopeExitCatch / [&]
				{
					fRemoveLockDirectory();
				}
			;

			CFile::fs_SetAttributes(LockDir, EFileAttrib_UnixAttributesValid | EFileAttrib_UserWrite | EFileAttrib_UserExecute);

			{
				CLockFile LockFile(LockDir / "TestLockFile");

				DMibExpect(umint(LockFile.f_Lock()), ==, umint(CLockFile::ELockResult_Locked));

				LockFile.f_Unlock();
			}

			RemoveLockDirectoryOnException.f_Clear();
			fRemoveLockDirectory();
		};

		DMibTestSuite("Permissions_UnresolvablePaths")
		{
			CStr TestDir = fg_CreateOwnTestDirectory("FileTestUnresolvableRights");

			CStr Loop = TestDir / "Loop";

			CFile::fs_CreateSymbolicLink("Loop", Loop, EFileAttrib_File, ESymbolicLinkFlag_None);

			{
				DMibTestPath("DanglingLink");

				CStr DanglingLink = TestDir / "Dangling";

				CFile::fs_CreateSymbolicLink("Target", DanglingLink, EFileAttrib_File, ESymbolicLinkFlag_None);

				CLockFile LockFile(DanglingLink);

				DMibExpect(umint(LockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_NoAccess));
				DMibExpectFalse(CFile::fs_FileExists(TestDir / "Target"));
			}

			for (CStr const &LockPath : {Loop / "x" / "Lock", Loop})
			{
				DMibTestPath(LockPath == Loop ? "LinkLoopAtPath" : "LinkLoopInDirectory");

				DMibExpectExceptionType(CFile::fs_CheckFileRights(LockPath, EFileRight_Write), CExceptionFile);

				CLockFile LockFile(LockPath);

				DMibExpect(umint(LockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_NoAccess));
			}

			{
				DMibTestPath("NameTooLong");

				CStr LongName;

				for (umint iChar = 0; iChar < 5000; ++iChar)
					LongName += "a";

				DMibExpect(CFile::fs_CheckFileRights(TestDir / LongName, EFileRight_Write), ==, ECheckFileRights_DoesNotExist);

				// The rights check treats an overlong name as missing. Only an attempt to create the file exposes the error.
				CLockFile LockFile(TestDir / LongName);

				DMibExpect(umint(LockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_NoAccess));

				{
					DMibTestPath("DontCreate");

					CLockFile DontCreateLockFile(TestDir / LongName, EFileOpen_Write | EFileOpen_DontCreate);

					DMibExpect(umint(DontCreateLockFile.f_Lock(10.0)), ==, umint(CLockFile::ELockResult_DoesNotExist));
				}
			}

			CFile::fs_DeleteDirectoryRecursive(TestDir, true);
		};
#endif

		DMibTestSuite("Find")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestFind";

			fg_TestAddCleanupPath(RootPath);

			CStr CurrentDir = RootPath + "/FileTestFind";
			if (CFile::fs_FileExists(CurrentDir))
				CFile::fs_DeleteDirectoryRecursive(CurrentDir, true);
			CFile::fs_CreateDirectory(CurrentDir);
			CFile::fs_CreateDirectory(CurrentDir + "/Dir1");
			CFile::fs_CreateDirectory(CurrentDir + "/Dir2");
			CFile::fs_CreateDirectory(CurrentDir + "/Dir3");
			CFile::fs_CreateDirectory(CurrentDir + "/Dir2/Dir1");
			{
				CFile File;
				File.f_Open(CurrentDir + "/Dir2/Dir1/TestFile", EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write("DATA", 4);
			}
			{
				CFile File;
				File.f_Open(CurrentDir + "/Dir2/TestFile", EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write("DATA", 4);
			}
			{
				CFile File;
				File.f_Open(CurrentDir + "/Dir1/TestFile", EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write("DATA", 4);
			}

			auto fGetFiles = [](TCVector<CFile::CFoundFile> const &_Files) -> TCVector<CStr>
				{
					TCVector<CStr> Files;

					for (auto &File : _Files)
						Files.f_Insert(File.m_Path);

					return Files;
				}
			;

			{
				DMibTestPath("Case0");
				CFile::CFindFilesOptions Options(CurrentDir + "/*", true);

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir3");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case1");
				CFile::CFindFilesOptions Options(CurrentDir + "/*", true);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2");

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir3");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case2");
				CFile::CFindFilesOptions Options(CurrentDir + "/TestFile", true);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2");

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case3");
				CFile::CFindFilesOptions Options(CurrentDir + "/TestFile", true);

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/TestFile");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case4");
				CFile::CFindFilesOptions Options(CurrentDir + "/Dir1", true);

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/Dir1");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case5");
				CFile::CFindFilesOptions Options(CurrentDir + "/*", true);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2/Dir1/*");

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir3");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case6");
				CFile::CFindFilesOptions Options(CurrentDir + "/*", false);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2/Dir1/*");
				Options.m_bRecursive = true;
				Options.m_AttribMask = EFileAttrib_File;

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/TestFile");

				FoundFiles.f_Sort();
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
			{
				DMibTestPath("Case7");
				CFile::CFindFilesOptions Options(CurrentDir + "/*", true);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2/Dir1/*");
				Options.m_AttribMask |= EFileAttrib_FindDirectoryLast;

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> FoundFiles0;
				TCVector<CStr> ExpectedFiles0;
				ExpectedFiles0.f_Insert(CurrentDir + "/Dir1/TestFile");
				ExpectedFiles0.f_Insert(CurrentDir + "/Dir1");

				TCVector<CStr> FoundFiles1;
				TCVector<CStr> ExpectedFiles1;
				ExpectedFiles1.f_Insert(CurrentDir + "/Dir2/Dir1");
				ExpectedFiles1.f_Insert(CurrentDir + "/Dir2/TestFile");
				ExpectedFiles1.f_Insert(CurrentDir + "/Dir2");

				TCVector<CStr> FoundFiles2;
				TCVector<CStr> ExpectedFiles2;
				ExpectedFiles2.f_Insert(CurrentDir + "/Dir3");

				for (auto &FoundFile : FoundFiles)
				{
					if (FoundFile.f_StartsWith(CurrentDir + "/Dir1"))
						FoundFiles0.f_Insert(FoundFile);
					else if (FoundFile.f_StartsWith(CurrentDir + "/Dir2"))
						FoundFiles1.f_Insert(FoundFile);
					else if (FoundFile.f_StartsWith(CurrentDir + "/Dir3"))
						FoundFiles2.f_Insert(FoundFile);
				}

				FoundFiles0.f_Sort();
				ExpectedFiles0.f_Sort();
				FoundFiles1.f_Sort();
				ExpectedFiles1.f_Sort();
				FoundFiles2.f_Sort();
				ExpectedFiles2.f_Sort();

				DMibExpect(FoundFiles0, ==, ExpectedFiles0);
				DMibExpect(FoundFiles1, ==, ExpectedFiles1);
				DMibExpect(FoundFiles2, ==, ExpectedFiles2);
			}
			{
				DMibTestPath("Case8");
				CFile::CFindFilesOptions Options(CurrentDir + "/*", true);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2/Dir1/*");

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));

				TCVector<CStr> FoundFiles0;
				TCVector<CStr> ExpectedFiles0;
				ExpectedFiles0.f_Insert(CurrentDir + "/Dir1");
				ExpectedFiles0.f_Insert(CurrentDir + "/Dir1/TestFile");

				TCVector<CStr> FoundFiles1;
				TCVector<CStr> ExpectedFiles1;
				ExpectedFiles1.f_Insert(CurrentDir + "/Dir2");
				ExpectedFiles1.f_Insert(CurrentDir + "/Dir2/Dir1");
				ExpectedFiles1.f_Insert(CurrentDir + "/Dir2/TestFile");

				TCVector<CStr> FoundFiles2;
				TCVector<CStr> ExpectedFiles2;
				ExpectedFiles2.f_Insert(CurrentDir + "/Dir3");

				for (auto &FoundFile : FoundFiles)
				{
					if (FoundFile.f_StartsWith(CurrentDir + "/Dir1"))
						FoundFiles0.f_Insert(FoundFile);
					else if (FoundFile.f_StartsWith(CurrentDir + "/Dir2"))
						FoundFiles1.f_Insert(FoundFile);
					else if (FoundFile.f_StartsWith(CurrentDir + "/Dir3"))
						FoundFiles2.f_Insert(FoundFile);
				}

				FoundFiles0.f_Sort();
				ExpectedFiles0.f_Sort();
				FoundFiles1.f_Sort();
				ExpectedFiles1.f_Sort();
				FoundFiles2.f_Sort();
				ExpectedFiles2.f_Sort();

				DMibExpect(FoundFiles0, ==, ExpectedFiles0);
				DMibExpect(FoundFiles1, ==, ExpectedFiles1);
				DMibExpect(FoundFiles2, ==, ExpectedFiles2);
			}
			{
				DMibTestPath("Symbolic Links");

				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_Directory, ESymbolicLinkFlag_None) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr DirSymLinkDestination = CurrentDir + "/TestDirSym";
					CFile::fs_CreateSymbolicLink(".", DirSymLinkDestination, EFileAttrib_Directory, ESymbolicLinkFlag_Relative | Flags);
				}

				CFile::CFindFilesOptions Options(CurrentDir + "/*", true);

				Options.m_ExcludePatterns = fg_CreateVector<CStr>("*/Dir2/Dir1/*");
				Options.m_bFollowLinks = false;
				Options.m_AttribMask = EFileAttrib_File | EFileAttrib_Directory;

				auto FoundFiles = fGetFiles(CFile::fs_FindFiles(Options));
				FoundFiles.f_Sort();

				TCVector<CStr> ExpectedFiles;
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir1/TestFile");

				ExpectedFiles.f_Insert(CurrentDir + "/Dir2");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/Dir1");
				ExpectedFiles.f_Insert(CurrentDir + "/Dir2/TestFile");

				ExpectedFiles.f_Insert(CurrentDir + "/Dir3");
				ExpectedFiles.f_Insert(CurrentDir + "/TestDirSym");
				ExpectedFiles.f_Sort();

				DMibExpect(FoundFiles, ==, ExpectedFiles);
			}
		};

		DMibTestSuite("Symlink")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestSymlink";

			fg_TestAddCleanupPath(RootPath);

			CStr CurrentDir = RootPath + "/FileTest2";
			if (CFile::fs_FileExists(CurrentDir))
				CFile::fs_DeleteDirectoryRecursive(CurrentDir, true);
			CFile::fs_CreateDirectory(CurrentDir);

			CFile::fs_CreateDirectory(CurrentDir + "/TestDir");
			{
				CFile File;
				File.f_Open(CurrentDir + "/TestFile", EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write("DATA", 4);
			}
			{
				CFile File;
				File.f_Open(CurrentDir + "/TestDir/TestFile", EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write("DATA", 4);
			}

			auto fFileContainData = [&](CStr const &_File) -> bool
				{
					if (!CFile::fs_FileExists(_File, EFileAttrib_File))
						return false;
					CFile File;
					File.f_Open(_File, EFileOpen_Read | EFileOpen_ShareAll);
					ch8 Data[5];
					Data[4] = 0;
					File.f_Read(Data, 4);
					return NMib::NStr::fg_StrCmp(Data, "DATA") == 0;
				}
			;

			{
				DMibTestPath("Absolute");
				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_Directory, ESymbolicLinkFlag_None) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr DirSymLinkDestination = CurrentDir + "/TestDirSym";
					CFile::fs_CreateSymbolicLink(CurrentDir + "/TestDir", DirSymLinkDestination, EFileAttrib_Directory, ESymbolicLinkFlag_None | Flags);
					CStr DirSymLink = CFile::fs_ResolveSymbolicLink(DirSymLinkDestination);
					DMibTest(DMibExpr(DirSymLink) == DMibExpr(CurrentDir + "/TestDir"));
					DMibTest(DMibExpr(CFile::fs_GetAttributes(DirSymLinkDestination)) & DMibExpr(EFileAttrib_Directory));
					auto FoundFiles = CFile::fs_FindFilesEx(DirSymLinkDestination, EFileAttrib_Link, false, false);
					DMibTest(DMibExpr(FoundFiles.f_GetLen()) == DMibExpr(1));
					if (!FoundFiles.f_IsEmpty())
						DMibTest((DMibExpr(FoundFiles[0].m_Attribs) & DMibExpr(EFileAttrib_Link | EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Link | EFileAttrib_Directory));

					if (!Flags)
						DMibTest(DMibExpr(fFileContainData(DirSymLinkDestination + "/TestFile")));
				}

				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_File, ESymbolicLinkFlag_None) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr FileSymLinkDestination = CurrentDir + "/TestFileSym";
					CFile::fs_CreateSymbolicLink(CurrentDir + "/TestFile", FileSymLinkDestination, EFileAttrib_File, ESymbolicLinkFlag_None | Flags);
					CStr FileSymLink = CFile::fs_ResolveSymbolicLink(FileSymLinkDestination);
					DMibTest(DMibExpr(FileSymLink) == DMibExpr(CurrentDir + "/TestFile"));
					DMibTest(!(DMibExpr(CFile::fs_GetAttributes(FileSymLinkDestination)) & DMibExpr(EFileAttrib_Directory)));
					auto FoundFilesFile = CFile::fs_FindFilesEx(FileSymLinkDestination, EFileAttrib_Link, false, false);
					DMibTest(DMibExpr(FoundFilesFile.f_GetLen()) == DMibExpr(1));
					if (!FoundFilesFile.f_IsEmpty())
						DMibTest((DMibExpr(FoundFilesFile[0].m_Attribs) & DMibExpr(EFileAttrib_Link | EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Link));

					if (!Flags)
						DMibTest(DMibExpr(fFileContainData(FileSymLinkDestination)));
				}
			}
			{
				DMibTestPath("Relative");
				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_Directory, ESymbolicLinkFlag_Relative) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr DirSymLinkDestination = CurrentDir + "/TestDirSymRelative";
					CFile::fs_CreateSymbolicLink("TestDir", DirSymLinkDestination, EFileAttrib_Directory, ESymbolicLinkFlag_Relative | Flags);
					CStr DirSymLink = CFile::fs_ResolveSymbolicLink(DirSymLinkDestination);
					DMibTest(DMibExpr(DirSymLink) == DMibExpr("TestDir"));
					DMibTest(DMibExpr(CFile::fs_GetAttributes(DirSymLinkDestination)) & DMibExpr(EFileAttrib_Directory));
					auto FoundFiles = CFile::fs_FindFilesEx(DirSymLinkDestination, EFileAttrib_Link, false, false);
					DMibTest(DMibExpr(FoundFiles.f_GetLen()) == DMibExpr(1));
					if (!FoundFiles.f_IsEmpty())
						DMibTest((DMibExpr(FoundFiles[0].m_Attribs) & DMibExpr(EFileAttrib_Link | EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Link | EFileAttrib_Directory));
					if (!Flags)
						DMibTest(DMibExpr(fFileContainData(DirSymLinkDestination + "/TestFile")));
				}

				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_File, ESymbolicLinkFlag_Relative) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr FileSymLinkDestination = CurrentDir + "/TestFileSymRelative";
					CFile::fs_CreateSymbolicLink("TestFile", FileSymLinkDestination, EFileAttrib_File, ESymbolicLinkFlag_Relative | Flags);
					CStr FileSymLink = CFile::fs_ResolveSymbolicLink(FileSymLinkDestination);
					DMibTest(DMibExpr(FileSymLink) == DMibExpr("TestFile"));
					DMibTest(!(DMibExpr(CFile::fs_GetAttributes(FileSymLinkDestination)) & DMibExpr(EFileAttrib_Directory)));
					auto FoundFilesFile = CFile::fs_FindFilesEx(FileSymLinkDestination, EFileAttrib_Link, false, false);
					DMibTest(DMibExpr(FoundFilesFile.f_GetLen()) == DMibExpr(1));
					if (!FoundFilesFile.f_IsEmpty())
						DMibTest((DMibExpr(FoundFilesFile[0].m_Attribs) & DMibExpr(EFileAttrib_Link | EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Link));
					if (!Flags)
						DMibTest(DMibExpr(fFileContainData(FileSymLinkDestination)));
				}
			}
#ifdef DPlatformFamily_Windows
			{
				DMibTestPath("DevicePath");
				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_Directory, ESymbolicLinkFlag_ConvertToDevicePath) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr DirSymLinkDestination = CurrentDir + "/TestDirSymDevicePath";
					CFile::fs_CreateSymbolicLink(CurrentDir + "/TestDir", DirSymLinkDestination, EFileAttrib_Directory, ESymbolicLinkFlag_ConvertToDevicePath | Flags);
					CStr DirSymLink = CFile::fs_ResolveSymbolicLink(DirSymLinkDestination);
					DMibTest(DMibExpr(DirSymLink) != DMibExpr(CurrentDir + "/TestDir"));
					DMibTest(DMibExpr(CFile::fs_GetAttributes(DirSymLinkDestination)) & DMibExpr(EFileAttrib_Directory));
					auto FoundFiles = CFile::fs_FindFilesEx(DirSymLinkDestination, EFileAttrib_Link, false, false);
					DMibTest(DMibExpr(FoundFiles.f_GetLen()) == DMibExpr(1));
					if (!FoundFiles.f_IsEmpty())
						DMibTest((DMibExpr(FoundFiles[0].m_Attribs) & DMibExpr(EFileAttrib_Link | EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Link | EFileAttrib_Directory));
					if (!Flags)
						DMibTest(DMibExpr(fFileContainData(DirSymLinkDestination + "/TestFile")));
				}

				{
					auto Flags = CFile::fs_CanCreateSymbolicLink(EFileAttrib_File, ESymbolicLinkFlag_ConvertToDevicePath) ? ESymbolicLinkFlag_None : ESymbolicLinkFlag_AllowEmulation;
					CStr FileSymLinkDestination = CurrentDir + "/TestFileSymDevicePath";
					CFile::fs_CreateSymbolicLink(CurrentDir + "/TestFile", FileSymLinkDestination, EFileAttrib_File, ESymbolicLinkFlag_ConvertToDevicePath | Flags);
					CStr FileSymLink = CFile::fs_ResolveSymbolicLink(FileSymLinkDestination);
					if (!Flags)
						DMibTest(DMibExpr(FileSymLink) != DMibExpr(CurrentDir + "/TestFile"));
					DMibTest(!(DMibExpr(CFile::fs_GetAttributes(FileSymLinkDestination)) & DMibExpr(EFileAttrib_Directory)));
					auto FoundFilesFile = CFile::fs_FindFilesEx(FileSymLinkDestination, EFileAttrib_Link, false, false);
					DMibTest(DMibExpr(FoundFilesFile.f_GetLen()) == DMibExpr(1));
					if (!FoundFilesFile.f_IsEmpty())
						DMibTest((DMibExpr(FoundFilesFile[0].m_Attribs) & DMibExpr(EFileAttrib_Link | EFileAttrib_Directory)) == DMibExpr(EFileAttrib_Link));
					if (!Flags)
						DMibTest(DMibExpr(fFileContainData(FileSymLinkDestination)));
				}
			}
#endif
			CFile::fs_DeleteDirectoryRecursive(CurrentDir);
		};
#ifdef DPlatformFamily_Windows
		DMibTestSuite("FindAncestorByIdentityDriveRoot")
		{
			// Windows interprets a bare drive like D: as that drive's current directory.
			CStr ProgramDirectory = CFile::fs_GetProgramDirectory();
			CStr Drive = CFile::fs_GetDrive(ProgramDirectory);
			CStr CurrentDirectory = CFile::fs_GetCurrentDirectory();
			CFile::fs_SetCurrentDirectory(ProgramDirectory);
			auto RestoreCurrentDirectory = g_OnScopeExit / [&]
				{
					CFile::fs_SetCurrentDirectory(CurrentDirectory);
				}
			;

			DMibExpectTrue(CFile::fs_GetUniqueIdentifier(Drive) == CFile::fs_GetUniqueIdentifier(Drive + "/"));
			DMibExpectFalse(CFile::fs_GetUniqueIdentifier(Drive) == CFile::fs_GetUniqueIdentifier(ProgramDirectory));

			CStr Relative = "stale";
			DMibExpectTrue(CFile::fs_FindAncestorByIdentity(Drive, Drive + "/", Relative));
			DMibExpect(Relative, ==, "");
			DMibExpectTrue(CFile::fs_FindAncestorByIdentity(Drive + "/MissingFindAncestorByIdentity", Drive, Relative));
			DMibExpect(Relative, ==, "MissingFindAncestorByIdentity");
			DMibExpectTrue(CFile::fs_FindAncestorByIdentity(ProgramDirectory, Drive, Relative));
			DMibExpect(Relative, ==, CFile::fs_MakePathRelative(ProgramDirectory, Drive + "/"));

			// The host needs an administrative share for this drive. Windows can refuse attribute queries on a bare share root.
			CStr Share = "//localhost/" + Drive.f_Left(1) + "$";
			if (CFile::fs_FileExists(Share / ProgramDirectory.f_Extract(3), EFileAttrib_Directory) && CFile::fs_FileExists(Share, EFileAttrib_Directory))
			{
				DMibTestPath("Share");
				DMibExpectTrue(CFile::fs_FindAncestorByIdentity(Share / "MissingFindAncestorByIdentity", Share, Relative));
				DMibExpect(Relative, ==, "MissingFindAncestorByIdentity");
				DMibExpectTrue(CFile::fs_FindAncestorByIdentity(Share / ProgramDirectory.f_Extract(3), Share + "/", Relative));
				DMibExpect(Relative, ==, ProgramDirectory.f_Extract(3));
			}
		};
#else
		DMibTestSuite("ResolveDirectory")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestResolveDirectory";
			fg_TestAddCleanupPath(RootPath);

			// CFile treats the backslash in the directory name as a separator. Recursive cleanup also needs search permission on Locked.
			auto fUnlock = [&]
				{
					if (CFile::fs_FileExists(RootPath / "Locked", EFileAttrib_Directory))
						CFile::fs_SetAttributes(RootPath / "Locked", EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_UserWrite | EFileAttrib_UserExecute);
				}
			;
			auto fPrepareRemove = [&]
				{
					::rmdir((RootPath + "/Backslash/a\\b").f_GetStr());
					fUnlock();
				}
			;
			fPrepareRemove();
			auto PrepareRemove = g_OnScopeExit / [&]
				{
					fPrepareRemove();
				}
			;
			if (CFile::fs_FileExists(RootPath))
				CFile::fs_DeleteDirectoryRecursive(RootPath, true);

			CFile::fs_CreateDirectory(RootPath);

			auto fResolve = [](CStr const &_Path, CStr &o_Failed) -> CStr
				{
					CStr Resolved;
					NContainer::TCSet<CStr> Dependencies;
					if (!CFile::fs_ResolveDirectory(_Path, Resolved, o_Failed, Dependencies))
						return CStr();

					return Resolved;
				}
			;

			CStr Failed;
			CStr RealRoot = fResolve(RootPath, Failed);
			DMibAssertFalse(RealRoot.f_IsEmpty());

			// The symlink target is stored verbatim, so the kernel looks up the backslash as part of the name.
			auto fMakeLink = [](CStr const &_Target, CStr const &_Link)
				{
					DMibTestPath(_Link);
					CFile::fs_CreateSymbolicLink(_Target, _Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
				}
			;

			{
				DMibTestPath("BackslashTargetWithSlashDirectory");
				CFile::fs_CreateDirectory(RootPath / "Slash/a/b");
				fMakeLink("a\\b", RootPath / "Slash/Link");

				Failed.f_Clear();
				DMibExpect(fResolve(RootPath / "Slash/Link", Failed), ==, "");
				DMibExpect(Failed, ==, RealRoot + "/Slash/a\\b");
			}
			{
				DMibTestPath("BackslashTargetWithBackslashDirectory");
				CFile::fs_CreateDirectory(RootPath / "Backslash");
				DMibAssert(::mkdir((RootPath + "/Backslash/a\\b").f_GetStr(), 0777), ==, 0);
				fMakeLink("a\\b", RootPath / "Backslash/Link");

				Failed.f_Clear();
				DMibExpect(fResolve(RootPath / "Backslash/Link", Failed), ==, RealRoot + "/Backslash/a\\b");
				DMibExpect(fResolve(RootPath + "/Backslash/Link/../a\\b", Failed), ==, RealRoot + "/Backslash/a\\b");
			}
			{
				DMibTestPath("SearchPermission");
				CFile::fs_CreateDirectory(RootPath / "Locked");
				CFile::fs_SetAttributes(RootPath / "Locked", EFileAttrib_UnixAttributesValid);
				auto Unlock = g_OnScopeExit / [&]
					{
						fUnlock();
					}
				;

				// Root can resolve . and .. inside Locked even with search permission removed.
				if (NSys::fg_UserManagement_GetProcessEffectiveUser() != "0")
				{
					Failed.f_Clear();
					DMibExpect(fResolve(RootPath / "Locked", Failed), ==, RealRoot / "Locked");
					DMibExpect(fResolve(RootPath + "/Locked/..", Failed), ==, "");
					DMibExpect(Failed, ==, RealRoot + "/Locked/..");
					Failed.f_Clear();
					DMibExpect(fResolve(RootPath + "/Locked/.", Failed), ==, "");
					DMibExpect(Failed, ==, RealRoot + "/Locked/.");
				}
			}
			{
				DMibTestPath("DotDotAfterLink");
				CFile::fs_CreateDirectory(RootPath / "Data/Deep/Sub");
				CFile::fs_CreateDirectory(RootPath / "Data/Temp");
				CFile::fs_CreateDirectory(RootPath / "Hops");
				CFile::fs_CreateSymbolicLink(RootPath / "Data/Deep", RootPath / "Hops/Hop", EFileAttrib_Directory, ESymbolicLinkFlag_None);

				NContainer::TCSet<CStr> Dependencies;
				CStr Resolved;
				DMibAssertTrue(CFile::fs_ResolveDirectory(RootPath + "/Hops/Hop/../Temp", Resolved, Failed, Dependencies));
				DMibExpect(Resolved, ==, RealRoot / "Data/Temp");
				DMibExpectTrue(!!Dependencies.f_FindEqual(RealRoot / "Hops"));
				DMibExpectTrue(!!Dependencies.f_FindEqual(RealRoot / "Data"));
			}
			{
				DMibTestPath("FindAncestorByIdentity");
				CStr Relative = "stale";
				DMibExpectTrue(CFile::fs_FindAncestorByIdentity(RealRoot / "Data/Deep/Sub/Missing", RootPath / "Hops/Hop", Relative));
				DMibExpect(Relative, ==, "Sub/Missing");
				DMibExpectTrue(CFile::fs_FindAncestorByIdentity(RootPath / "Hops/Hop", RealRoot / "Data/Deep", Relative));
				DMibExpect(Relative, ==, "");
				DMibExpectFalse(CFile::fs_FindAncestorByIdentity(RootPath / "Data/Temp", RootPath / "Hops/Hop", Relative));

				CStr CurrentDirectory = CFile::fs_GetCurrentDirectory();
				CFile::fs_SetCurrentDirectory(RootPath);
				auto RestoreCurrentDirectory = g_OnScopeExit / [&]
					{
						CFile::fs_SetCurrentDirectory(CurrentDirectory);
					}
				;
				DMibExpectTrue(CFile::fs_FindAncestorByIdentity("Data/Deep/Sub", ".", Relative));
				DMibExpect(Relative, ==, "Data/Deep/Sub");
			}

			fPrepareRemove();
			CFile::fs_DeleteDirectoryRecursive(RootPath, true);
		};
#endif
		DMibTestSuite("Time")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestTime";

			fg_TestAddCleanupPath(RootPath);

			CStr CurrentDir = RootPath + "/FileTest3";
			if (CFile::fs_FileExists(CurrentDir))
				CFile::fs_DeleteDirectoryRecursive(CurrentDir, true);
			CFile::fs_CreateDirectory(CurrentDir);

			NTime::CTime CreationTime = NTime::CTimeConvert::fs_CreateTime(2005, 01, 01, 22, 16, 05, 0.75757575757575757575);
			NTime::CTime ModificationTime = NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 22, 16, 05, 0.75757575757575757575);
			NTime::CTime AccessTime = NTime::CTimeConvert::fs_CreateTime(2005, 06, 01, 22, 16, 05, 0.75757575757575757575);

			NTime::CTimeSpan Precision = NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(0.000000001);
#if defined(DPlatformFamily_Windows)
			Precision = NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(0.0000001);
#elif defined(DPlatformFamily_macOS)
			if (CSystem::ms_PlatformVersion < 10'13'00)
				Precision = NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(2.0);
#endif

			auto fDiffFileTime = [&](NTime::CTime const &_Left, NTime::CTime const &_Right) -> fp64
				{
					if (_Left > _Right)
					{
						auto Diff = (_Left - _Right);
						if (Diff > Precision)
							return Diff.f_GetSecondsFraction();
					}
					else
					{
						auto Diff = (_Right - _Left);
						if (Diff > Precision)
							return Diff.f_GetSecondsFraction();
					}

					return 0.0;
				}
			;

			{
				DMibTestPath("ByFile");
				CStr TestFileName = CFile::fs_AppendPath(CurrentDir, "ByFile.file");
				{
					CFile File;
					File.f_Open(TestFileName, EFileOpen_Write);
					File.f_SetCreationTime(CreationTime);
					File.f_SetWriteTime(ModificationTime);
					File.f_SetAccessTime(AccessTime);
				}
				{
					CFile File;
					File.f_Open(TestFileName, EFileOpen_Read);
#ifndef DPlatformFamily_Linux
					DMibExpectFalse(fDiffFileTime(File.f_GetCreationTime(), CreationTime));
#endif
					DMibExpectFalse(fDiffFileTime(File.f_GetWriteTime(), ModificationTime));
					DMibExpectFalse(fDiffFileTime(File.f_GetAccessTime(), AccessTime));
				}
			}
			{
				DMibTestPath("ByPath");
				CStr TestFileName = CFile::fs_AppendPath(CurrentDir, "ByPath.file");
				{
					CFile File;
					File.f_Open(TestFileName, EFileOpen_Write);
				}
				CFile::fs_SetCreationTime(TestFileName, CreationTime);
				CFile::fs_SetWriteTime(TestFileName, ModificationTime);
				CFile::fs_SetAccessTime(TestFileName, AccessTime);
#ifndef DPlatformFamily_Linux
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetCreationTime(TestFileName), CreationTime));
#endif
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetWriteTime(TestFileName), ModificationTime));
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetAccessTime(TestFileName), AccessTime));

				// Link on non-link file
#ifndef DPlatformFamily_Linux
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetCreationTimeOnLink(TestFileName), CreationTime));
#endif
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetWriteTimeOnLink(TestFileName), ModificationTime));
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetAccessTimeOnLink(TestFileName), AccessTime));
			}
			{
				DMibTestPath("OnLinks");
				CStr TestFileNameLinkedTo = CFile::fs_AppendPath(CurrentDir, "LinkedTo.file");
				{
					CFile File;
					File.f_Open(TestFileNameLinkedTo, EFileOpen_Write);
				}
				CStr TestFileName = CFile::fs_AppendPath(CurrentDir, "OnLink.file");
				CFile::fs_CreateSymbolicLink("LinkedTo.file", TestFileName, EFileAttrib_File, ESymbolicLinkFlag_Relative);

				CFile::fs_SetCreationTime(TestFileName, CreationTime);
				CFile::fs_SetWriteTime(TestFileName, ModificationTime);
				CFile::fs_SetAccessTime(TestFileName, AccessTime);
#ifndef DPlatformFamily_Linux
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetCreationTime(TestFileName), CreationTime));
#endif
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetWriteTime(TestFileName), ModificationTime));
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetAccessTime(TestFileName), AccessTime));
			}
			{
				DMibTestPath("Links");
				CStr TestFileNameLinkedTo = CFile::fs_AppendPath(CurrentDir, "LinkedTo2.file");
				{
					CFile File;
					File.f_Open(TestFileNameLinkedTo, EFileOpen_Write);
				}
				CStr TestFileName = CFile::fs_AppendPath(CurrentDir, "Link.file");
				CFile::fs_CreateSymbolicLink("LinkedTo2.file", TestFileName, EFileAttrib_File, ESymbolicLinkFlag_Relative);
				NTime::CTime LinkedToFileTime = NTime::CTimeConvert::fs_CreateTime(2008, 06, 01, 22, 16, 05, 0.75757575757575757575);

				CFile::fs_SetCreationTimeOnLink(TestFileName, CreationTime);
				CFile::fs_SetCreationTime(TestFileName, LinkedToFileTime);

				CFile::fs_SetWriteTimeOnLink(TestFileName, ModificationTime);
				CFile::fs_SetWriteTime(TestFileName, LinkedToFileTime);

				CFile::fs_SetAccessTime(TestFileName, LinkedToFileTime);
				CFile::fs_SetAccessTimeOnLink(TestFileName, AccessTime);

#ifndef DPlatformFamily_Linux
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetCreationTimeOnLink(TestFileName), CreationTime));
#endif
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetWriteTimeOnLink(TestFileName), ModificationTime));
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetAccessTimeOnLink(TestFileName), AccessTime));

#ifndef DPlatformFamily_Linux
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetCreationTime(TestFileName), LinkedToFileTime));
#endif
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetWriteTime(TestFileName), LinkedToFileTime));
				DMibExpectFalse(fDiffFileTime(CFile::fs_GetAccessTime(TestFileName), LinkedToFileTime));
			}

			CFile::fs_DeleteDirectoryRecursive(CurrentDir);
		};
		DMibTestSuite("TimePrecision")
		{
			// Tests for the precision of file time conversion
			// On POSIX: tests integer arithmetic conversion between CTime and timespec
			// On Windows: tests conversion between CTime and FILETIME

			CStr RootPath = CFile::fs_GetProgramDirectory() / "TimespecConversionTest";

			fg_TestAddCleanupPath(RootPath);

			if (CFile::fs_FileExists(RootPath))
				CFile::fs_DeleteDirectoryRecursive(RootPath, true);
			CFile::fs_CreateDirectory(RootPath);

			using namespace NMib::NTime;

			// Platform-specific precision for file timestamps
			// POSIX timespec: nanosecond precision (1e-9)
			// Windows FILETIME: 100-nanosecond precision (1e-7)
			NTime::CTimeSpan TimePrecision = NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(1_ns);
			bool bHasHighPrecision = true;
			bool bHasNanosecondPrecision = true;

#if defined(DPlatformFamily_Windows)
			// Windows FILETIME has 100-nanosecond precision (not nanosecond)
			TimePrecision = NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(100_ns);
			bHasNanosecondPrecision = false;
#elif defined(DPlatformFamily_macOS)
			// On older macOS, file system might have lower precision
			if (CSystem::ms_PlatformVersion < 10'13'00)
			{
				TimePrecision = NTime::CTimeSpanConvert::fs_CreateSpanFromSeconds(2_seconds);
				bHasHighPrecision = false;
				bHasNanosecondPrecision = false;
			}
#endif

			auto fDiffTime = [&](NTime::CTime const &_Left, NTime::CTime const &_Right) -> fp64
				{
					if (_Left > _Right)
					{
						auto Diff = (_Left - _Right);
						if (Diff > TimePrecision)
							return Diff.f_GetSecondsFraction();
					}
					else
					{
						auto Diff = (_Right - _Left);
						if (Diff > TimePrecision)
							return Diff.f_GetSecondsFraction();
					}

					return 0.0;
				}
			;

			auto fTestTimeRoundTrip = [&](CStr const &_Path, NTime::CTime const &_Time)
				{
					DMibTestPath("{}"_f << _Path);
					CStr TestFileName = CFile::fs_AppendPath(RootPath, _Path + ".file");
					{
						CFile File;
						File.f_Open(TestFileName, EFileOpen_Write);
						File.f_SetWriteTime(_Time);
					}
					{
						CFile File;
						File.f_Open(TestFileName, EFileOpen_Read);
						DMibExpectFalse(fDiffTime(File.f_GetWriteTime(), _Time));
					}
				}
			;

			{
				DMibTestPath("FractionPrecision");
				// Test various fractions to ensure integer arithmetic preserves precision
				fTestTimeRoundTrip("Fraction_0", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.0));
				fTestTimeRoundTrip("Fraction_0_1", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.1));
				fTestTimeRoundTrip("Fraction_0_25", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.25));
				fTestTimeRoundTrip("Fraction_0_5", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.5));
				fTestTimeRoundTrip("Fraction_0_75", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.75));
				fTestTimeRoundTrip("Fraction_0_9", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.9));
				fTestTimeRoundTrip("Fraction_0_99", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.99));
				fTestTimeRoundTrip("Fraction_0_999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.999));
				fTestTimeRoundTrip("Fraction_0_9999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.9999));
				fTestTimeRoundTrip("Fraction_0_99999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.99999));
				fTestTimeRoundTrip("Fraction_0_999999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.999999));
				fTestTimeRoundTrip("Fraction_0_9999999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.9999999));
				fTestTimeRoundTrip("Fraction_0_99999999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.99999999));
				fTestTimeRoundTrip("Fraction_0_999999999", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.999999999));
			}

			if (bHasHighPrecision)
			{
				DMibTestPath("FractionIntPrecision");
				// Test using raw fraction integers for precise control
				constexpr uint64 c_MaxFrac = NTime::NPrivate::CConst::mc_FractionDividend - 1;

				// Test values near maximum fraction - these should round up to 46 seconds
				// when converted to nanoseconds (since c_MaxFrac is very close to 1.0)
				auto fTestMaxFracRoundsUp = [&](CStr const &_Path, uint64 _FracInt)
					{
						DMibTestPath("{}"_f << _Path);
						CStr TestFileName = CFile::fs_AppendPath(RootPath, _Path + ".file");
						NTime::CTime OriginalTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, _FracInt);
						NTime::CTime ExpectedRoundedTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 46, 0);
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Write);
							File.f_SetWriteTime(OriginalTime);
						}
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Read);
							NTime::CTime ReadTime = File.f_GetWriteTime();
							// Should round up to exactly 46.0 seconds - use exact comparison
							DMibExpect(ReadTime, ==, ExpectedRoundedTime);
						}
					}
				;

				fTestMaxFracRoundsUp("FractionInt_Max", c_MaxFrac);
				fTestMaxFracRoundsUp("FractionInt_Max_Minus_1", c_MaxFrac - 1);
				fTestMaxFracRoundsUp("FractionInt_Max_Minus_10", c_MaxFrac - 10);
				fTestMaxFracRoundsUp("FractionInt_Max_Minus_100", c_MaxFrac - 100);
				fTestMaxFracRoundsUp("FractionInt_Max_Minus_1000", c_MaxFrac - 1000);

				// Test values near zero
				fTestTimeRoundTrip("FractionInt_0", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, 0));
				fTestTimeRoundTrip("FractionInt_1", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, 1));
				fTestTimeRoundTrip("FractionInt_10", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, 10));
				fTestTimeRoundTrip("FractionInt_100", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, 100));
				fTestTimeRoundTrip("FractionInt_1000", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, 1000));

				// Test half value
				fTestTimeRoundTrip("FractionInt_Half", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, NTime::NPrivate::CConst::mc_FractionDividend / 2));
			}

			if (bHasHighPrecision)
			{
				DMibTestPath("NanosecondBoundaries");
				// Test nanosecond boundary values
				// These values are chosen to test the integer arithmetic rounding

				// 1 nanosecond = mc_FractionDividend / 1e9 internal units
				// These constants match fsg_TimespecToCTime in Malterlib_Core_PlatformImp_POSIX_File.hpp
				constexpr uint64 c_Billion = 1'000'000'000;
				constexpr uint64 c_Divisor = NTime::NPrivate::CConst::mc_FractionDividend / c_Billion;
				constexpr uint64 c_Remainder = NTime::NPrivate::CConst::mc_FractionDividend % c_Billion;

				// Convert nanoseconds to internal fraction using the same formula as fsg_TimespecToCTime
				auto fNsToFrac = [](uint64 _Nanoseconds) -> uint64
					{
						return _Nanoseconds * c_Divisor + _Nanoseconds * c_Remainder / c_Billion;
					}
				;

				// Test exact nanosecond multiples - these should round-trip exactly
				auto fTestExactNs = [&](CStr const &_Path, uint64 _Nanoseconds)
					{
						DMibTestPath("{}"_f << _Path);
						CStr TestFileName = CFile::fs_AppendPath(RootPath, _Path + ".file");
						NTime::CTime OriginalTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, fNsToFrac(_Nanoseconds));
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Write);
							File.f_SetWriteTime(OriginalTime);
						}
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Read);
							NTime::CTime ReadTime = File.f_GetWriteTime();
							DMibExpect(fg_Abs(ReadTime - OriginalTime), ==, NTime::CTimeSpan::fs_Zero());
						}
					}
				;

				// Tests that require true nanosecond precision (POSIX only)
				// Windows FILETIME has 100-nanosecond precision, so values not divisible by 100 will be rounded
				if (bHasNanosecondPrecision)
				{
					fTestExactNs("Ns_1", 1);
					fTestExactNs("Ns_10", 10);
					fTestExactNs("Ns_999999999", 999'999'999);
				}

				// Tests that work on both POSIX (nanosecond) and Windows (100-nanosecond) precision
				// These values are exact multiples of 100ns
				fTestExactNs("Ns_100", 100);
				fTestExactNs("Ns_1000", 1000);
				fTestExactNs("Ns_1000000", 1'000'000);
				fTestExactNs("Ns_500000000", 500'000'000);

				// Test rounding behavior at nanosecond boundaries (POSIX only)
				// The rounding formula is: (FractionInt + c_Divisor/2) / c_Divisor
				// Values >= c_Divisor/2 round up, values < c_Divisor/2 round down
				// Note: c_Divisor is odd, so c_Divisor/2 truncates to slightly below 0.5ns
				auto fTestRoundsTo = [&](CStr const &_Path, uint64 _FracInt, uint64 _ExpectedNs)
					{
						DMibTestPath("{}"_f << _Path);
						CStr TestFileName = CFile::fs_AppendPath(RootPath, _Path + ".file");
						NTime::CTime OriginalTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, _FracInt);
						NTime::CTime ExpectedTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, fNsToFrac(_ExpectedNs));
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Write);
							File.f_SetWriteTime(OriginalTime);
						}
						{
							CFile File;
							File.f_Open(TestFileName, EFileOpen_Read);
							NTime::CTime ReadTime = File.f_GetWriteTime();
							DMibExpect(fg_Abs(ReadTime - ExpectedTime), ==, NTime::CTimeSpan::fs_Zero());
						}
					}
				;

				// Test rounding down: c_Divisor/2 rounds to 0 (since c_Divisor is odd, 2*(c_Divisor/2) < c_Divisor)
				fTestRoundsTo("At_Half_RoundsTo_0", c_Divisor / 2, 0);

				// These tests require nanosecond precision (POSIX only)
				if (bHasNanosecondPrecision)
				{
					// Test rounding up: c_Divisor/2 + 1 rounds to 1
					fTestRoundsTo("Above_Half_RoundsTo_1", c_Divisor / 2 + 1, 1);
					// Test rounding from 1.5ns: fNsToFrac(1) + c_Divisor/2 rounds to 1 (not 2)
					fTestRoundsTo("At_1_5_RoundsTo_1", fNsToFrac(1) + c_Divisor / 2, 1);
					// Test rounding from just above 1.5ns
					fTestRoundsTo("Above_1_5_RoundsTo_2", fNsToFrac(1) + c_Divisor / 2 + 1, 2);
				}
				else
				{
					// Test rounding behavior at 100-nanosecond boundaries (Windows)
					// Windows FILETIME has 100ns precision, so we test at those boundaries
					constexpr uint64 c_TenMillion = 10'000'000;
					constexpr uint64 c_Divisor100ns = NTime::NPrivate::CConst::mc_FractionDividend / c_TenMillion;
					constexpr uint64 c_Remainder100ns = NTime::NPrivate::CConst::mc_FractionDividend % c_TenMillion;

					// Convert 100-nanosecond units to internal fraction
					auto f100nsToFrac = [](uint64 _Units100ns) -> uint64
						{
							constexpr uint64 c_TenMillion = 10'000'000;
							constexpr uint64 c_Divisor100ns = NTime::NPrivate::CConst::mc_FractionDividend / c_TenMillion;
							constexpr uint64 c_Remainder100ns = NTime::NPrivate::CConst::mc_FractionDividend % c_TenMillion;
							return _Units100ns * c_Divisor100ns + _Units100ns * c_Remainder100ns / c_TenMillion;
						}
					;

					auto fTestRoundsTo100ns = [&](CStr const &_Path, uint64 _FracInt, uint64 _Expected100ns)
						{
							DMibTestPath("{}"_f << _Path);
							CStr TestFileName = CFile::fs_AppendPath(RootPath, _Path + ".file");
							NTime::CTime OriginalTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, _FracInt);
							NTime::CTime ExpectedTime = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, f100nsToFrac(_Expected100ns));
							{
								CFile File;
								File.f_Open(TestFileName, EFileOpen_Write);
								File.f_SetWriteTime(OriginalTime);
							}
							{
								CFile File;
								File.f_Open(TestFileName, EFileOpen_Read);
								NTime::CTime ReadTime = File.f_GetWriteTime();
								DMibExpect(fg_Abs(ReadTime - ExpectedTime), ==, NTime::CTimeSpan::fs_Zero());
							}
						}
					;

					// Test rounding up: c_Divisor100ns/2 + 1 rounds to 1 (100ns)
					fTestRoundsTo100ns("Above_Half_RoundsTo_100ns", c_Divisor100ns / 2 + 1, 1);
					// Test rounding from 1.5 * 100ns: f100nsToFrac(1) + c_Divisor100ns/2 rounds to 1 (not 2)
					fTestRoundsTo100ns("At_1_5_RoundsTo_100ns", f100nsToFrac(1) + c_Divisor100ns / 2, 1);
					// Test rounding from just above 1.5 * 100ns
					fTestRoundsTo100ns("Above_1_5_RoundsTo_200ns", f100nsToFrac(1) + c_Divisor100ns / 2 + 1, 2);
				}
			}

			if (bHasHighPrecision)
			{
				DMibTestPath("OverflowHandling");
				// Test values near the overflow boundary where nanoseconds might round to 1 billion
				// The fix handles this by incrementing seconds and setting nanoseconds to 0

				constexpr uint64 c_Billion = 1'000'000'000;
				constexpr uint64 c_Divisor = NTime::NPrivate::CConst::mc_FractionDividend / c_Billion;
				constexpr uint64 c_MaxNsValue = c_Divisor * (c_Billion - 1);

				// Values very close to 1 second
				fTestTimeRoundTrip("NearOverflow_1", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, c_MaxNsValue));
				fTestTimeRoundTrip("NearOverflow_2", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, c_MaxNsValue + c_Divisor / 4));
				fTestTimeRoundTrip("NearOverflow_3", NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, c_MaxNsValue + c_Divisor / 2));

				// Test that overflow case correctly increments seconds
				// When the fraction is very close to 1, nanoseconds should round up and
				// the second counter should be incremented
				constexpr uint64 c_MaxFrac = NTime::NPrivate::CConst::mc_FractionDividend - 1;
				NTime::CTime TimeNearOverflow = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 45, c_MaxFrac);
				NTime::CTime TimeNextSecond = NTime::CTimeConvert::fs_CreateTimeIntFrac(2024, 6, 15, 12, 30, 46, 0);

				CStr TestFileNearOverflow = CFile::fs_AppendPath(RootPath, "NearOverflow.file");
				CStr TestFileNextSecond = CFile::fs_AppendPath(RootPath, "NextSecond.file");

				{
					CFile File;
					File.f_Open(TestFileNearOverflow, EFileOpen_Write);
					File.f_SetWriteTime(TimeNearOverflow);
				}
				{
					CFile File;
					File.f_Open(TestFileNextSecond, EFileOpen_Write);
					File.f_SetWriteTime(TimeNextSecond);
				}

				NTime::CTime ReadNearOverflow;
				NTime::CTime ReadNextSecond;
				{
					CFile File;
					File.f_Open(TestFileNearOverflow, EFileOpen_Read);
					ReadNearOverflow = File.f_GetWriteTime();
				}
				{
					CFile File;
					File.f_Open(TestFileNextSecond, EFileOpen_Read);
					ReadNextSecond = File.f_GetWriteTime();
				}

				// Both should be exactly the same - the near-overflow time should have
				// rounded up to exactly 46.0 seconds
				DMibExpect(ReadNearOverflow, ==, ReadNextSecond);
				DMibExpect(ReadNearOverflow, ==, TimeNextSecond);
			}

			{
				DMibTestPath("YearRange");
				// Test that precision is preserved across different years
				fTestTimeRoundTrip("Year_1970", NTime::CTimeConvert::fs_CreateTime(1970, 1, 1, 0, 0, 0, 0.123456789));
				fTestTimeRoundTrip("Year_2000", NTime::CTimeConvert::fs_CreateTime(2000, 6, 15, 12, 30, 45, 0.987654321));
				fTestTimeRoundTrip("Year_2024", NTime::CTimeConvert::fs_CreateTime(2024, 12, 31, 23, 59, 59, 0.999999999));
				fTestTimeRoundTrip("Year_2038", NTime::CTimeConvert::fs_CreateTime(2038, 1, 19, 3, 14, 6, 0.5));
				// Note: Year 3000 not tested - many file systems can't represent dates that far in the future
			}

			{
				DMibTestPath("SpecificValues");
				// Test specific problematic values that might have caused precision issues before the fix
				// These are values that would truncate badly with floating-point arithmetic

				// Value that has a repeating decimal in floating-point
				fTestTimeRoundTrip("Repeating_Third", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 1.0 / 3.0));
				fTestTimeRoundTrip("Repeating_Sixth", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 1.0 / 6.0));
				fTestTimeRoundTrip("Repeating_Seventh", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 1.0 / 7.0));

				// Powers of 2 fractions (exact in binary)
				fTestTimeRoundTrip("Binary_0_5", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.5));
				fTestTimeRoundTrip("Binary_0_25", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.25));
				fTestTimeRoundTrip("Binary_0_125", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.125));
				fTestTimeRoundTrip("Binary_0_0625", NTime::CTimeConvert::fs_CreateTime(2024, 6, 15, 12, 30, 45, 0.0625));

				// Value from the original file test that was used
				fTestTimeRoundTrip("OriginalTestValue", NTime::CTimeConvert::fs_CreateTime(2005, 05, 01, 22, 16, 05, 0.75757575757575757575));
			}

			CFile::fs_DeleteDirectoryRecursive(RootPath, true);
		};
#ifdef DPlatformFamily_Windows
		DMibTestSuite("Windows Deletion")
		{
			CStr RootPath = CFile::fs_GetProgramDirectory() / "FileTestWindowsDeletion";
			fg_TestAddCleanupPath(RootPath);
			CFile::fs_CreateDirectory(RootPath);

			CStr TestFile = RootPath / "Test.file";

			CFile::fs_WriteStringToFile(TestFile, "Empty", true);

			CFile File;
			File.f_Open(TestFile, EFileOpen_Read);

			DMibExpectException
				(
					CFile::fs_DeleteFile(TestFile)
					, DMibImpExceptionInstance
					(
						NFile::CExceptionFile
						, "Windows returned an error from CreateFileW(Delete)({0}): 32 The process cannot access the file because it is being used by another process.\n"
						"Windows returned an error from DeleteFile({0}): 32 The process cannot access the file because it is being used by another process."_f
						<< TestFile
					)
				)
			;
		};
#endif
	}

	DMibTestRegister(CFile_Tests, Malterlib::File);
}
