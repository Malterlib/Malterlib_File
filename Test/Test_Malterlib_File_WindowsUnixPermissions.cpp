// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>

#ifdef DPlatformFamily_Windows

#include <Mib/Core/PlatformSpecific/WindowsFilePath>
#include <Mib/Core/PlatformSpecific/WindowsString>
#include <Mib/Core/PlatformSpecific/WindowsUnixPermissions>
#include <Mib/File/File>
#include <Mib/Test/Test>
#include <Mib/Thread/Thread>

#include <AclAPI.h>
#include <ShlObj.h>
#include <sddl.h>

namespace
{
	using namespace NMib;
	using namespace NMib::NFile;
	using namespace NMib::NStr;

	struct CWindowsUnixPermissions_Tests : NMib::NTest::CTest
	{
		void f_DoTests();
	};

	// In SDDL, WD in the trustee field means Everyone and D:P protects the DACL from inheritance.
	CStr fg_GetAcl(CStr const &_Path)
	{
		PSECURITY_DESCRIPTOR pDescriptor = nullptr;
		PACL pAcl = nullptr;
		DWORD Error = GetNamedSecurityInfoW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &pAcl, nullptr, &pDescriptor);
		if (Error)
			DMibError("Could not read the DACL for '{}' (Windows error {})"_f << _Path << Error);

		LPWSTR pString = nullptr;
		ConvertSecurityDescriptorToStringSecurityDescriptorW(pDescriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &pString, nullptr);
		CStr Result = CWStr(pString);
		LocalFree(pString);
		LocalFree(pDescriptor);

		return Result;
	}

	void fg_SetAcl(CStr const &_Path, CStr const &_Acl)
	{
		PSECURITY_DESCRIPTOR pDescriptor = nullptr;
		if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(CWStr(_Acl), SDDL_REVISION_1, &pDescriptor, nullptr))
			DMibError("Could not parse security descriptor '{}'"_f << _Acl);

		auto Cleanup = g_OnScopeExit / [&]
			{
				LocalFree(pDescriptor);
			}
		;
		if (!SetFileSecurityW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path), DACL_SECURITY_INFORMATION, pDescriptor))
			DMibError("Could not set the DACL for '{}' (Windows error {})"_f << _Path << uint32(GetLastError()));
	}

	// Windows can abbreviate a SID in SDDL, so compare entries in the form Windows returns.
	CStr fg_AsWindowsWritesIt(CStr const &_Entry)
	{
		PSECURITY_DESCRIPTOR pDescriptor = nullptr;
		if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(CWStr("D:" + _Entry), SDDL_REVISION_1, &pDescriptor, nullptr))
			DMibError("Could not parse access control entry '{}'"_f << _Entry);

		LPWSTR pString = nullptr;
		ConvertSecurityDescriptorToStringSecurityDescriptorW(pDescriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &pString, nullptr);
		CStr Result = CWStr(pString);
		LocalFree(pString);
		LocalFree(pDescriptor);

		return Result.f_Extract(2);
	}

	// An elevated token can name Administrators as the default owner.
	CStr fg_TakeOwnership(CStr const &_Path)
	{
		HANDLE pToken = nullptr;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &pToken))
			DMibError("Could not open the process token (Windows error {})"_f << uint32(GetLastError()));

		auto Cleanup = g_OnScopeExit / [&]
			{
				CloseHandle(pToken);
			}
		;

		alignas(void *) uint8 UserData[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
		DWORD nBytes = 0;
		if (!GetTokenInformation(pToken, TokenUser, UserData, sizeof(UserData), &nBytes))
			DMibError("Could not read the user SID from the process token (Windows error {})"_f << uint32(GetLastError()));

		PSID pUser = reinterpret_cast<TOKEN_USER *>(UserData)->User.Sid;
		CWStr Path = NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path);
		if (DWORD Error = SetNamedSecurityInfoW(Path.f_GetStrUniqueWritable(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, pUser, nullptr, nullptr, nullptr))
			DMibError("Could not assign '{}' to the test user (Windows error {})"_f << _Path << uint32(Error));

		LPWSTR pString = nullptr;
		ConvertSidToStringSidW(pUser, &pString);
		CStr Result = CWStr(pString);
		LocalFree(pString);

		return Result;
	}

	void fg_SetMode(CStr const &_Path, uint32 _Mode)
	{
		CFile::fs_SetAttributes(_Path, EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(_Mode));
	}

	uint32 fg_GetMode(CStr const &_Path)
	{
		return NMib::NPlatform::fg_UnixPermissions_ToMode(CFile::fs_GetAttributes(_Path));
	}

	void fg_Write(CStr const &_Path, uint32 _Mode)
	{
		CFile::fs_WriteStringToFile(_Path, "Test", false, EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(_Mode));
	}

	CStr fg_CreateRoot(CStr const &_Name)
	{
		CStr Root = CFile::fs_GetProgramDirectory() / "WindowsUnixPermissions" / _Name;
		if (CFile::fs_FileExists(Root))
			CFile::fs_DeleteDirectoryRecursive(Root);
		CFile::fs_CreateDirectory(Root);
		// Keep the test independent of the program directory's traverse grants.
		fg_SetAcl(Root, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)(A;OICI;FRFX;;;WD)");

		return Root;
	}

	void CWindowsUnixPermissions_Tests::f_DoTests()
	{
		DMibTestSuite("Enabled")
		{
			DMibExpectTrue(NMib::NPlatform::g_bUnixPermissions);
			DMibExpect(CFile::fs_GetSupportedAttributes() & EFileAttrib_AllUnixPermissions, ==, EFileAttrib_AllUnixPermissions);
			DMibExpect(CFile::fs_GetValidAttributes(), ==, EFileAttrib_UnixAttributesValid);
		};

		DMibTestSuite("All modes")
		{
			CStr Root = fg_CreateRoot("AllModes");
			CStr File = Root / "File";
			CStr Directory = Root / "Directory";
			CFile::fs_WriteStringToFile(File, "Test");
			CFile::fs_CreateDirectory(Directory);

			umint nWrong = 0;
			for (uint32 Mode = 0; Mode <= 0777; ++Mode)
			{
				for (auto &Path : {File, Directory})
				{
					fg_SetMode(Path, Mode);
					if (fg_GetMode(Path) != Mode)
						++nWrong;
				}
			}
			DMibExpect(nWrong, ==, 0);

			fg_SetMode(File, 0);
			fg_SetMode(Directory, 0);
			fg_SetMode(Directory, 0700);
			CFile::fs_DeleteFile(File);
			DMibExpectFalse(CFile::fs_FileExists(File));
		};

		DMibTestSuite("Private file")
		{
			CStr Root = fg_CreateRoot("PrivateFile");
			CStr File = Root / "File";

			fg_Write(File, 0600);
			CStr Acl = fg_GetAcl(File);
			DMibExpectTrue(Acl.f_StartsWith("D:P"));
			DMibExpect(Acl.f_Find(";;;WD)"), <, 0);
			DMibExpect(fg_GetMode(File), ==, 0600);
			DMibExpect(CFile::fs_ReadStringFromFile(File, true), ==, "Test");

			fg_SetMode(File, 0644);
			DMibExpect(fg_GetAcl(File).f_Find("(A;;FR;;;WD)"), >=, 0);
		};

		DMibTestSuite("A file on a server with another group")
		{
			// OW means OWNER RIGHTS. Local Service (LS) stands in for a different group SID.
			CStr Root = fg_CreateRoot("Server");
			CStr File = Root / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			fg_SetAcl(File, "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFWSDWD;;;OW)(A;;FRFW;;;LS)");
			DMibExpect(fg_GetMode(File), ==, 0660);
		};

		DMibTestSuite("A list with the rights of the owner that was made by hand")
		{
			CStr File = fg_CreateRoot("ByHand") / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			for (ch8 const *pAccount : {"WD", "BU", "AU"})
			{
				DMibTestPath(pAccount);
				fg_SetAcl(File, "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)(A;;FRFX;;;{})"_f << pAccount);
				DMibExpect(fg_GetMode(File), ==, 0755);
			}
		};

		DMibTestSuite("Permissions replace those of a replaced file")
		{
			CStr Root = fg_CreateRoot("Replace");
			CStr File = Root / "File";
			fg_Write(File, 0644);
			fg_Write(File + ".tmp", 0600);

			CFile::fs_AtomicReplaceFile(File + ".tmp", File);
			DMibExpect(fg_GetMode(File), ==, 0600);
			DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
		};

		DMibTestSuite("A class with less than a later one")
		{
			CStr Root = fg_CreateRoot("Deny");
			CStr File = Root / "File";
			fg_Write(File, 0604);

			// For 0604 the group denial must precede the read grant to Everyone.
			CStr Acl = fg_GetAcl(File);
			aint iDeny = Acl.f_Find("(D;");
			DMibExpect(iDeny, >=, 0);
			DMibExpect(iDeny, <, Acl.f_Find(";;;WD)"));
			DMibExpect(fg_GetMode(File), ==, 0604);
		};

		DMibTestSuite("A private directory protects what is in it")
		{
			CStr Root = fg_CreateRoot("PrivateDirectory");
			CStr Private = Root / "Private";
			CFile::fs_CreateDirectory(Private);
			fg_SetMode(Private, 0700);

			{
				DMibTestPath("Without permissions of its own");
				CStr File = Private / "Inherits";
				CFile::fs_WriteStringToFile(File, "Test");
				DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
				DMibExpect(fg_GetMode(File) & 0077, ==, 0);
			}
			{
				DMibTestPath("Mode 0644 without an Everyone grant");
				CStr File = Private / "Readable";
				fg_Write(File, 0644);
				DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
				DMibExpect(fg_GetMode(File), ==, 0644);
			}
			{
				DMibTestPath("Mode 0755 subdirectory under a private parent");
				CStr Open = Private / "Open";
				CFile::fs_CreateDirectory(Open);
				fg_SetMode(Open, 0755);
				CStr File = Open / "Readable";
				fg_Write(File, 0644);
				DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
				DMibExpect(fg_GetMode(Open), ==, 0755);
			}
			if (IsUserAnAdmin())
			{
				DMibTestPath("Two directories that are open below one that isn't");
				CStr Directory = Root / "Accounts";
				CFile::fs_CreateDirectory(Directory);
				fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;LS)");
				for (umint iDirectory = 0; iDirectory < 2; ++iDirectory)
				{
					Directory = Directory / "Open";
					CFile::fs_CreateDirectory(Directory);
					fg_SetMode(Directory, 0755);
				}
				CFile::fs_WriteStringToFile(Directory / "Inherits", "Test");
				DMibExpect(fg_GetAcl(Directory / "Inherits").f_Find("S-1-0-0"), <, 0);
				DMibExpect(fg_GetMode(Directory / "Inherits") & 0700, ==, 0700);
			}
			{
				DMibTestPath("Opened afterwards");
				fg_SetMode(Private, 0755);
				DMibExpect(fg_GetAcl(Private / "Inherits").f_Find(";;;WD)"), >=, 0);
			}
		};

		DMibTestSuite("A directory that only lets some accounts in")
		{
			// Local Service (LS) stands in for a user with explicit traverse access.
			CStr Root = fg_CreateRoot("Accounts");
			CStr Directory = Root / "Directory";
			CFile::fs_CreateDirectory(Directory);
			fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;LS)");

			CStr File = Directory / "File";
			fg_Write(File, 0644);
			DMibExpect(fg_GetAcl(File).f_Find("(A;;FR;;;LS)"), >=, 0);
			DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
			DMibExpect(fg_GetAcl(File).f_Find("(D;"), <, 0);
			DMibExpect(fg_GetMode(File), ==, 0644);

			fg_SetMode(File, 0640);
			DMibExpect(fg_GetAcl(File).f_Find(";;;LS)"), <, 0);
			DMibExpect(fg_GetMode(File), ==, 0640);

			CStr Inherits = Directory / "Inherits";
			CFile::fs_WriteStringToFile(Inherits, "Test");
			CStr Acl = fg_GetAcl(Inherits);
			DMibExpectTrue(CFile::fs_IsFileWritable(Inherits));
			CFile::fs_MakeFileWritable(Inherits, true);
			DMibExpect(fg_GetAcl(Inherits), ==, Acl);
		};

		DMibTestSuite("A directory that lets its owner in without a name")
		{
			// A share can use OWNER RIGHTS instead of a named SID.
			CStr Root = fg_CreateRoot("DirectoryOwner");
			CStr Directory = Root / "Directory";
			CFile::fs_CreateDirectory(Directory);
			CStr User = fg_TakeOwnership(Directory);
			CStr UserCanRead = fg_AsWindowsWritesIt("(A;;FR;;;{})"_f << User);
			fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)");

			CStr File = Directory / "File";
			fg_Write(File, 0644);
			DMibExpect(fg_GetAcl(File).f_Find(UserCanRead), >=, 0);
			DMibExpect(fg_GetAcl(File).f_Find(";;;OW)"), <, 0);
			DMibExpect(fg_GetMode(File), ==, 0644);

			fg_SetMode(File, 0600);
			DMibExpect(fg_GetAcl(File).f_Find(UserCanRead), <, 0);
			DMibExpect(fg_GetMode(File), ==, 0600);

			fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;{})"_f << User);
			CStr Named = Directory / "Named";
			fg_Write(Named, 0644);
			DMibTest(DMibExpr(fg_GetAcl(Named).f_Find(UserCanRead)) >= DMibExpr(0));
			DMibTest(DMibExpr(fg_GetMode(Named)) == DMibExpr(0644));
		};

		DMibTestSuite("Permissions of a new file are only set once")
		{
			CStr Directory = fg_CreateRoot("Same");
			fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)(A;OICI;FRFX;;;LS)");
			for (umint iDirectory = 0; iDirectory < 2; ++iDirectory)
			{
				Directory = Directory / "Directory";
				CFile::fs_CreateDirectory(Directory);
				fg_TakeOwnership(Directory);
				fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)");
				fg_SetMode(Directory, 0755);
			}

			// The initial protected DACL lacks the auto-inherited flag (AI). A share may refuse a second write.
			CStr File = Directory / "File";
			fg_Write(File, 0644);
			CStr Acl = fg_GetAcl(File);
			DMibExpectTrue(Acl.f_StartsWith("D:P("));
			DMibExpect(Acl.f_Find("(A;;FR;;;LS)"), >=, 0);
		};

		DMibTestSuite("A directory that its owner closes and opens again")
		{
			CStr Root = fg_CreateRoot("Reopened");
			CStr Directory = Root / "Directory";
			CFile::fs_CreateDirectory(Directory);
			fg_TakeOwnership(Directory);
			fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)");
			fg_SetMode(Directory, 0700);
			CStr File = Directory / "File";
			CFile::fs_WriteStringToFile(File, "Test");

			CStr Acl = fg_GetAcl(File);
			fg_SetMode(Directory, 0);
			DMibExpect(fg_GetAcl(File), !=, Acl);
			fg_SetMode(Directory, 0700);
			DMibExpect(fg_GetAcl(File), ==, Acl);
			DMibExpect(CFile::fs_ReadStringFromFile(File), ==, "Test");
		};

		DMibTestSuite("Links")
		{
			CStr Root = fg_CreateRoot("Links");
			CStr Private = Root / "Private";
			CFile::fs_CreateDirectory(Private);
			fg_SetMode(Private, 0700);
			CFile::fs_CreateSymbolicLink(Private, Root / "Directory", EFileAttrib_Directory, ESymbolicLinkFlag_None);

			fg_Write(Root / "Directory/File", 0644);
			DMibExpect(fg_GetAcl(Private / "File").f_Find(";;;WD)"), <, 0);

			// Creating a file symlink may require elevation.
			if (!IsUserAnAdmin())
				return;

			{
				DMibTestPath("To a file in a private directory");
				CFile::fs_CreateSymbolicLink(Private / "File", Root / "ToPrivate", EFileAttrib_File, ESymbolicLinkFlag_None);
				fg_SetMode(Root / "ToPrivate", 0666);
				DMibExpect(fg_GetMode(Private / "File"), ==, 0666);
				DMibExpect(fg_GetAcl(Private / "File").f_Find(";;;WD)"), <, 0);
			}

			CStr File = Root / "File";
			fg_Write(File, 0644);
			CFile::fs_CreateSymbolicLink(File, Root / "Link", EFileAttrib_File, ESymbolicLinkFlag_None);
			fg_SetMode(Root / "Link", 0600);
			DMibExpect(fg_GetMode(File), ==, 0600);
			DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
		};

		DMibTestSuite("A short relative path")
		{
			CStr Private = fg_CreateRoot("Relative") / "Private";
			CFile::fs_CreateDirectory(Private);
			fg_SetMode(Private, 0700);
			fg_Write(Private / "key", 0600);

			CStr Previous = CFile::fs_GetCurrentDirectory();
			CFile::fs_SetCurrentDirectory(Private);
			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_SetCurrentDirectory(Previous);
				}
			;
			fg_SetMode("key", 0644);
			DMibExpect(fg_GetMode(Private / "key"), ==, 0644);
			DMibExpect(fg_GetAcl(Private / "key").f_Find(";;;WD)"), <, 0);
		};

		DMibTestSuite("Setting the same permissions keeps the other attributes")
		{
			CStr Root = fg_CreateRoot("Attributes");
			CStr File = Root / "File";
			fg_Write(File, 0644);
			CFile::fs_SetAttributes(File, CFile::fs_GetAttributes(File) | EFileAttrib_UnixAttributesValid | EFileAttrib_ReadOnly | EFileAttrib_Hidden);
			EFileAttrib Attributes = CFile::fs_GetAttributes(File);
			fg_SetMode(Root, 0755);
			CFile::fs_SetUnixAttributesRecursive(Root, NMib::NPlatform::fg_UnixPermissions_FromMode(0644), NMib::NPlatform::fg_UnixPermissions_FromMode(0755));
			DMibExpectTrue((Attributes & (EFileAttrib_ReadOnly | EFileAttrib_Hidden)) == (EFileAttrib_ReadOnly | EFileAttrib_Hidden));
			DMibExpect(CFile::fs_GetAttributes(File), ==, Attributes);
		};

		DMibTestSuite("Opening up a private tree")
		{
			CStr Root = fg_CreateRoot("Recursive");
			CStr Tree = Root / "Tree";
			CStr File = Tree / "Directory/File";
			CFile::fs_CreateDirectory(CFile::fs_GetPath(File));
			fg_SetMode(Tree, 0700);
			fg_SetMode(CFile::fs_GetPath(File), 0700);
			fg_Write(File, 0600);

			auto fOpen = [&]
				{
					return CFile::fs_SetUnixAttributesRecursive(Tree, NMib::NPlatform::fg_UnixPermissions_FromMode(0644), NMib::NPlatform::fg_UnixPermissions_FromMode(0755));
				}
			;
			DMibExpectTrue(fOpen());
			DMibExpect(fg_GetAcl(File).f_Find("(A;;FR;;;WD)"), >=, 0);
			DMibExpectFalse(fOpen());
		};

		DMibTestSuite("Found files and long paths")
		{
			CStr Directory = fg_CreateRoot("Find");
			for (umint iDirectory = 0; iDirectory < 6; ++iDirectory)
				Directory = Directory / "A directory with a name that is long enough to get past the limit";
			CFile::fs_CreateDirectory(Directory);
			fg_Write(Directory / "File", 0640);

			auto Files = CFile::fs_FindFilesEx(Directory / "*", EFileAttrib_File, false, false);
			DMibAssert(Files.f_GetLen(), ==, 1);
			DMibExpect(NMib::NPlatform::fg_UnixPermissions_ToMode(Files[0].m_Attribs), ==, 0640);
		};

		DMibTestSuite("A read-only file with an attribute that is stored")
		{
			CStr Root = fg_CreateRoot("Executable");
			CStr File = Root / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			EFileAttrib Attributes = EFileAttrib_UnixAttributesValid | EFileAttrib_Executable | NMib::NPlatform::fg_UnixPermissions_FromMode(0555);
			for (umint iTime = 0; iTime < 2; ++iTime)
			{
				DMibTestPath("{}"_f << iTime);
				CFile::fs_SetAttributes(File, Attributes);
				DMibExpect(fg_GetMode(File), ==, 0555);
				DMibExpectTrue((CFile::fs_GetAttributes(File) & EFileAttrib_Executable) != 0);
			}

			CFile::fs_MakeFileWritable(File, false);
			DMibExpectFalse(CFile::fs_IsFileWritable(File));
			DMibExpectTrue(CFile::fs_MakeFileWritable(File, true));
			DMibExpectTrue(CFile::fs_IsFileWritable(File));
			DMibExpectTrue((CFile::fs_GetAttributes(File) & EFileAttrib_Executable) != 0);

			{
				DMibTestPath("Removed");
				CFile::fs_SetAttributes(File, EFileAttrib_UnixAttributesValid | EFileAttrib_ReadOnly | NMib::NPlatform::fg_UnixPermissions_FromMode(0444));
				DMibExpect(fg_GetMode(File), ==, 0444);
				DMibExpectFalse(CFile::fs_IsFileWritable(File));
				DMibExpectTrue((CFile::fs_GetAttributes(File) & EFileAttrib_Executable) == 0);
			}
		};

		DMibTestSuite("Two threads that remove an attribute that is stored")
		{
			CStr File = fg_CreateRoot("Threads") / "File";
			CFile::fs_WriteStringToFile(File, "Test");

			CStr Error;
			for (umint iTime = 0; iTime < 200 && !Error; ++iTime)
			{
				CFile::fs_SetAttributes(File, EFileAttrib_UnixAttributesValid | EFileAttrib_Executable | NMib::NPlatform::fg_UnixPermissions_FromMode(0700));

				NMib::NAtomic::TCAtomic<umint> nReady{0};
				auto fRemove = [&](CStr &o_Error)
					{
						++nReady;
						while (nReady.f_Load() != 2)
							;

						try
						{
							fg_SetMode(File, 0600);
						}
						catch (NException::CException const &_Exception)
						{
							o_Error = _Exception.f_GetErrorStr();
						}
					}
				;

				CStr ThreadError;
				auto pThread = NMib::NThread::CThreadObject::fs_StartThread
					(
						[&](NMib::NThread::CThreadObject *_pThread) -> aint
						{
							fRemove(ThreadError);
							return 0;
						}
						, "Remove attribute"
					)
				;
				fRemove(Error);
				pThread->f_Stop();
				if (!Error)
					Error = ThreadError;
			}
			DMibExpect(Error, ==, "");
		};

		DMibTestSuite("Files without permissions")
		{
			CStr Root = fg_CreateRoot("Unset");
			CStr File = Root / "File";
			CFile::fs_WriteStringToFile(File, "Test");

			CStr Acl = fg_GetAcl(File);
			DMibExpectFalse(Acl.f_StartsWith("D:P"));

			CFile::fs_MakeFileWritable(File, false);
			DMibExpectFalse(CFile::fs_IsFileWritable(File));
			CFile::fs_MakeFileWritable(File, true);
			DMibExpectTrue(CFile::fs_IsFileWritable(File));
			DMibExpect(fg_GetAcl(File), ==, Acl);
		};

		DMibTestSuite("Disabled")
		{
			CStr Root = fg_CreateRoot("Disabled");
			CStr File = Root / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			CStr Acl = fg_GetAcl(File);

			NMib::NPlatform::g_bUnixPermissions = false;
			auto Cleanup = g_OnScopeExit / [&]
				{
					NMib::NPlatform::g_bUnixPermissions = true;
				}
			;

			fg_SetMode(File, 0600);
			DMibExpect(fg_GetAcl(File), ==, Acl);
			DMibExpect(CFile::fs_GetSupportedAttributes() & EFileAttrib_AllUnixPermissions, ==, EFileAttrib_None);
		};

		DMibTestSuite("Permissions that were only stored")
		{
			CStr Root = fg_CreateRoot("Stored");
			CStr File = Root / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			uint32 Mode = fg_GetMode(File);
			{
				NMib::NPlatform::g_bUnixPermissions = false;
				auto Cleanup = g_OnScopeExit / [&]
					{
						NMib::NPlatform::g_bUnixPermissions = true;
					}
				;
				fg_SetMode(File, 0123);
				DMibExpect(fg_GetMode(File), ==, 0123);
			}

			DMibExpect(fg_GetMode(File), ==, Mode);
		};
	}

	DMibTestRegister(CWindowsUnixPermissions_Tests, Malterlib::File);
}

#endif
