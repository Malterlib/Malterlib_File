// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>

#ifdef DPlatformFamily_Windows

#include <Mib/Core/PlatformSpecific/WindowsFilePath>
#include <Mib/Core/PlatformSpecific/WindowsString>
#include <Mib/Core/PlatformSpecific/WindowsUnixPermissions>
#include <Mib/File/DirectoryManifest>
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

	void fg_SetAcl(CStr const &_Path, CStr const &_Acl, bool _bInherit = false)
	{
		PSECURITY_DESCRIPTOR pDescriptor = nullptr;
		if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(CWStr(_Acl), SDDL_REVISION_1, &pDescriptor, nullptr))
			DMibError("Could not parse security descriptor '{}'"_f << _Acl);

		auto Cleanup = g_OnScopeExit / [&]
			{
				LocalFree(pDescriptor);
			}
		;
		CWStr Path = NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path);
		if (_bInherit)
		{
			PACL pAcl = nullptr;
			BOOL bPresent = FALSE;
			BOOL bDefaulted = FALSE;
			GetSecurityDescriptorDacl(pDescriptor, &bPresent, &pAcl, &bDefaulted);
			constexpr SECURITY_INFORMATION c_Information = DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION;
			if (DWORD Error = SetNamedSecurityInfoW(Path.f_GetStrUniqueWritable(), SE_FILE_OBJECT, c_Information, nullptr, nullptr, pAcl, nullptr))
				DMibError("Could not set the DACL for '{}' (Windows error {})"_f << _Path << uint32(Error));

			return;
		}
		if (!SetFileSecurityW(Path, DACL_SECURITY_INFORMATION, pDescriptor))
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

	void fg_SetModeOnLink(CStr const &_Path, uint32 _Mode)
	{
		CFile::fs_SetAttributesOnLink(_Path, EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(_Mode));
	}

	uint32 fg_GetModeOnLink(CStr const &_Path)
	{
		return NMib::NPlatform::fg_UnixPermissions_ToMode(CFile::fs_GetAttributesOnLink(_Path));
	}

	// A nonempty _Acl replaces the link's DACL before reading it back.
	CStr fg_AclOnLink(CStr const &_Path, CStr const &_Acl = {})
	{
		HANDLE pLink = CreateFileW
			(
				NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path)
				, READ_CONTROL | (_Acl ? WRITE_DAC : 0)
				, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE
				, nullptr
				, OPEN_EXISTING
				, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT
				, nullptr
			)
		;
		if (pLink == INVALID_HANDLE_VALUE)
			DMibError("Could not open the link '{}' (Windows error {})"_f << _Path << uint32(GetLastError()));

		PSECURITY_DESCRIPTOR pDescriptor = nullptr;
		LPWSTR pString = nullptr;
		auto Cleanup = g_OnScopeExit / [&]
			{
				LocalFree(pString);
				LocalFree(pDescriptor);
				CloseHandle(pLink);
			}
		;
		if (_Acl)
		{
			if
			(
				!ConvertStringSecurityDescriptorToSecurityDescriptorW(CWStr(_Acl), SDDL_REVISION_1, &pDescriptor, nullptr)
				|| !SetKernelObjectSecurity(pLink, DACL_SECURITY_INFORMATION, pDescriptor)
			)
			{
				DMibError("Could not set the DACL of the link '{}' (Windows error {})"_f << _Path << uint32(GetLastError()));
			}
			LocalFree(fg_Exchange(pDescriptor, nullptr));
		}
		if (DWORD Error = GetSecurityInfo(pLink, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &pDescriptor))
			DMibError("Could not read the DACL of the link '{}' (Windows error {})"_f << _Path << Error);

		ConvertSecurityDescriptorToStringSecurityDescriptorW(pDescriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &pString, nullptr);

		return CWStr(pString);
	}

	bool fg_HasBackupPrivilege()
	{
		HANDLE pToken = nullptr;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &pToken))
			return false;

		PRIVILEGE_SET Privileges{};
		Privileges.PrivilegeCount = 1;
		BOOL bEnabled = FALSE;
		if (!LookupPrivilegeValueW(nullptr, L"SeBackupPrivilege", &Privileges.Privilege[0].Luid) || !PrivilegeCheck(pToken, &Privileges, &bEnabled))
			bEnabled = FALSE;
		CloseHandle(pToken);

		return bEnabled;
	}

	void fg_Write(CStr const &_Path, uint32 _Mode)
	{
		CFile::fs_WriteStringToFile(_Path, "Test", false, EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(_Mode));
	}

	void fg_SetRootAcl(CStr const &_Root)
	{
		fg_SetAcl(_Root, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)(A;OICI;FRFX;;;WD)");
	}

	CStr fg_CreateRoot(CStr const &_Name)
	{
		CStr Root = CFile::fs_GetProgramDirectory() / "WindowsUnixPermissions" / _Name;
		if (CFile::fs_FileExists(Root))
			CFile::fs_DeleteDirectoryRecursive(Root);
		CFile::fs_CreateDirectory(Root);
		// Keep the test independent of the program directory's traverse grants.
		fg_SetRootAcl(Root);

		return Root;
	}

	// Windows localizes built-in account names.
	CStr fg_GetName(CStr const &_Sid)
	{
		PSID pSid = nullptr;
		if (!ConvertStringSidToSidW(CWStr(_Sid), &pSid))
			DMibError("Could not parse SID '{}'"_f << _Sid);

		ch16 Name[256];
		ch16 Domain[256];
		DWORD nName = 256;
		DWORD nDomain = 256;
		SID_NAME_USE Use = SidTypeUnknown;
		BOOL bFound = LookupAccountSidW(nullptr, pSid, Name, &nName, Domain, &nDomain, &Use);
		LocalFree(pSid);
		if (!bFound)
			DMibError("Could not resolve SID '{}' to an account name (Windows error {})"_f << _Sid << uint32(GetLastError()));

		return "{}\\{}"_f << CWStr(Domain) << CWStr(Name);
	}

	CStr fg_GetError(NFunction::TCFunctionNoAlloc<void ()> const &_fToRun)
	{
		try
		{
			_fToRun();
		}
		catch (NException::CException const &_Exception)
		{
			return _Exception.f_GetErrorStr();
		}

		return {};
	}

	// Approximate an unelevated caller with a restricted token and a deny-only Administrators SID.
	void fg_RunNotElevated(NFunction::TCFunctionNoAlloc<void ()> const &_fToRun, bool _bLowIntegrity = false)
	{
		PSID pAdministrators = nullptr;
		ConvertStringSidToSidW(L"S-1-5-32-544", &pAdministrators);
		SID_AND_ATTRIBUTES Disable{pAdministrators, 0};
		PSID pLow = nullptr;
		ConvertStringSidToSidW(L"S-1-16-4096", &pLow);
		TOKEN_MANDATORY_LABEL Low{{pLow, SE_GROUP_INTEGRITY}};
		HANDLE pProcess = nullptr;
		HANDLE pRestricted = nullptr;
		HANDLE pThread = nullptr;
		bool bImpersonates
			= OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &pProcess)
			&& CreateRestrictedToken(pProcess, DISABLE_MAX_PRIVILEGE, 1, &Disable, 0, nullptr, 0, nullptr, &pRestricted)
			&& DuplicateTokenEx(pRestricted, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenImpersonation, &pThread)
			&& (!_bLowIntegrity || SetTokenInformation(pThread, TokenIntegrityLevel, &Low, sizeof(Low) + GetLengthSid(pLow)))
			&& SetThreadToken(nullptr, pThread)
		;
		DWORD LastError = GetLastError();

		if (bImpersonates)
		{
			_fToRun();
			RevertToSelf();
		}

		for (HANDLE pToken : {pProcess, pRestricted, pThread})
		{
			if (pToken)
				CloseHandle(pToken);
		}
		LocalFree(pAdministrators);
		LocalFree(pLow);
		if (!bImpersonates)
			DMibError("Could not impersonate a restricted user (Windows error {})"_f << uint32(LastError));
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

		DMibTestSuite("Entries that are only inherited")
		{
			CStr Directory = fg_CreateRoot("InheritOnly") / "Directory";
			CFile::fs_CreateDirectory(Directory);
			fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)(A;OICIIO;FA;;;LS)");
			DMibExpect(fg_GetMode(Directory), ==, 0700);
		};

		DMibTestSuite("An open file that was renamed")
		{
			CStr Root = fg_CreateRoot("Renamed");
			CStr Before = Root / "Before";
			CStr After = Root / "After";
			fg_Write(Before, 0644);
			CFile OpenFile;
			OpenFile.f_Open(Before, EFileOpen_Write | EFileOpen_DontTruncate | EFileOpen_ShareAll);
			CFile::fs_RenameFile(Before, After);
			fg_Write(Before, 0640);
			DMibExpect(OpenFile.f_GetAttributes(), ==, CFile::fs_GetAttributes(After));
			OpenFile.f_SetAttributes(EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0600));
			DMibExpect(fg_GetMode(After), ==, 0600);
			DMibExpect(fg_GetMode(Before), ==, 0640);
		};

		DMibTestSuite("A file that isn't open")
		{
			CFile Closed;
			DMibExpect
				(
					fg_GetError
					(
						[&]
						{
							Closed.f_SetOwner("S-1-5-18");
						}
					)
					, !=
					, ""
				)
			;
			DMibExpect
				(
					fg_GetError
					(
						[&]
						{
							Closed.f_SetGroup("S-1-5-32-545");
						}
					)
					, !=
					, ""
				)
			;
		};

		DMibTestSuite("SetAttributesOnLink on a regular file")
		{
			CStr File = fg_CreateRoot("NoLink") / "File";
			fg_Write(File, 0644);
			CFile::fs_SetAttributesOnLink(File, EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0600));
			DMibExpect(fg_GetMode(File), ==, 0600);
		};

		DMibTestSuite("Inheritance and failed writes")
		{
			CStr Root = fg_CreateRoot("Rare");
			auto fHoldStream = [](CStr const &_File) -> HANDLE
				{
					CWStr Stream = NFile::NPlatform::fg_ConvertToWindowsPathLocal(_File) + ":IdsExtAttribs:$DATA";
					return CreateFileW(Stream, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
				}
			;
			CStr OthersWrite = "(A;;0x12019f;;;";
			{
				DMibTestPath("A link doesn't inherit once it has a mode");
				CStr Directory = Root / "Inherit";
				CStr Link = Directory / "Link";
				CStr Emulated = Directory / "Emulated";
				CFile::fs_CreateDirectory(Directory);
				CFile::fs_CreateDirectory(Root / "Target");
				CFile::fs_CreateSymbolicLink(Root / "Target", Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
				fg_Write(Emulated, 0644);
				CFile::fs_SetAttributes(Emulated, EFileAttrib_Link | EFileAttrib_EmulatedLink);
				fg_SetModeOnLink(Link, 0777);
				fg_SetModeOnLink(Emulated, 0777);
				DMibExpectTrue(fg_AclOnLink(Link).f_StartsWith("D:P"));
				DMibExpectTrue(fg_AclOnLink(Emulated).f_StartsWith("D:P"));

				fg_SetAcl(Directory, "D:(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)(A;OICI;0x1301bf;;;LS)", true);
				DMibExpect(fg_AclOnLink(Link).f_Find(";;;LS)"), <, 0);
				DMibExpect(fg_AclOnLink(Emulated).f_Find(";;;LS)"), <, 0);
			}
			{
				DMibTestPath("A failed conversion to an emulated link");
				CStr File = Root / "Conversion";
				fg_Write(File, 0666);
				HANDLE pStream = fHoldStream(File);
				DMibAssertTrue(pStream != INVALID_HANDLE_VALUE);
				CStr Error = fg_GetError
					(
						[&]
						{
							CFile::fs_SetAttributes(File, EFileAttrib_Link | EFileAttrib_EmulatedLink | EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0666));
						}
					)
				;
				CloseHandle(pStream);
				DMibExpect(Error, !=, "");
				DMibExpectTrue((CFile::fs_GetAttributesOnLink(File) & EFileAttrib_EmulatedLink) == 0);
				DMibExpect(fg_GetAcl(File).f_Find(OthersWrite), >=, 0);
				DMibExpectTrue(!NMib::NPlatform::fg_UnixPermissions_GetEmulatedLinkFlags(NFile::NPlatform::fg_ConvertToWindowsPathLocal(File)));
			}
			{
				DMibTestPath("A failed conversion keeps the mode");
				CStr File = Root / "ConversionMode";
				fg_Write(File, 0600);
				HANDLE pStream = fHoldStream(File);
				DMibAssertTrue(pStream != INVALID_HANDLE_VALUE);
				CStr Error = fg_GetError
					(
						[&]
						{
							CFile::fs_SetAttributes(File, EFileAttrib_Link | EFileAttrib_EmulatedLink | EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0666));
						}
					)
				;
				CloseHandle(pStream);
				DMibExpect(Error, !=, "");
				DMibExpect(fg_GetMode(File), ==, 0600);
				DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
			}
			{
				DMibTestPath("A failed write keeps the file read-only");
				CStr File = Root / "ReadOnly";
				fg_Write(File, 0644);
				CFile::fs_SetAttributes(File, EFileAttrib_ReadOnly);
				HANDLE pStream = fHoldStream(File);
				if (pStream == INVALID_HANDLE_VALUE)
				{
					CFile::fs_SetAttributes(File, EFileAttrib_Executable);
					CFile::fs_SetAttributes(File, EFileAttrib_Executable | EFileAttrib_ReadOnly);
					pStream = CreateFileW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(File) + ":IdsExtAttribs:$DATA", GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
				}
				DMibAssertTrue(pStream != INVALID_HANDLE_VALUE);
				CStr Error = fg_GetError
					(
						[&]
						{
							CFile::fs_SetAttributes(File, EFileAttrib_Hidden | EFileAttrib_EmulatedLink | EFileAttrib_Link | EFileAttrib_ReadOnly);
						}
					)
				;
				CloseHandle(pStream);
				DMibExpect(Error, !=, "");
				DMibExpectTrue((CFile::fs_GetAttributes(File) & EFileAttrib_ReadOnly) != 0);
				CFile::fs_SetAttributes(File, EFileAttrib_None);
			}
			{
				DMibTestPath("An emulated link with an empty attribute stream");
				CStr File = Root / "Empty";
				fg_Write(File, 0644);
				CFile::fs_SetAttributes(File, EFileAttrib_Link | EFileAttrib_EmulatedLink);
				fg_SetModeOnLink(File, 0777);
				HANDLE pStream = CreateFileW
					(
						NFile::NPlatform::fg_ConvertToWindowsPathLocal(File) + ":IdsExtAttribs:$DATA"
						, GENERIC_WRITE
						, FILE_SHARE_READ
						, nullptr
						, TRUNCATE_EXISTING
						, 0
						, nullptr
					)
				;
				DMibAssertTrue(pStream != INVALID_HANDLE_VALUE);
				CloseHandle(pStream);
				DMibExpectTrue((CFile::fs_GetAttributesOnLink(File) & EFileAttrib_EmulatedLink) != 0);
				fg_SetModeOnLink(File, 0666);
				DMibExpect(fg_GetAcl(File).f_Find(OthersWrite), <, 0);
			}
			{
				DMibTestPath("An open link with write access to its attributes only");
				CStr Target = Root / "OpenTarget";
				CStr Link = Root / "OpenLink";
				CFile::fs_CreateDirectory(Target);
				fg_SetMode(Target, 0755);
				CFile::fs_CreateSymbolicLink(Target, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
				{
					CFile OpenLink;
					OpenLink.f_Open(Link, EFileOpen_WriteAttribs | EFileOpen_ShareAll | EFileOpen_Link | EFileOpen_Directory);
					OpenLink.f_SetAttributes(EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0700));
				}
				DMibExpect(fg_GetModeOnLink(Link), ==, 0700);
				DMibExpect(fg_GetMode(Target), ==, 0755);
			}
			if (IsUserAnAdmin())
			{
				DMibTestPath("A file link that points to a directory");
				CStr Directory = Root / "Mismatched";
				CStr Link = Root / "MismatchedLink";
				CFile::fs_CreateDirectory(Directory);
				DMibAssertTrue(CreateSymbolicLinkW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(Link), NFile::NPlatform::fg_ConvertToWindowsPathLocal(Directory), 0) != 0);
				CStr Acl = fg_GetAcl(Directory);
				CStr Error = fg_GetError
					(
						[&]
						{
							fg_SetMode(Link, 0750);
						}
					)
				;
				DMibExpect(Error, !=, "");
				DMibExpect(fg_GetAcl(Directory), ==, Acl);
			}
			{
				DMibTestPath("A truncated attribute stream");
				CStr File = Root / "Truncated";
				fg_Write(File, 0644);
				HANDLE pStream = CreateFileW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(File) + ":IdsExtAttribs:$DATA", GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
				DMibAssertTrue(pStream != INVALID_HANDLE_VALUE);
				DWORD nWritten = 0;
				WriteFile(pStream, "ab", 2, &nWritten, nullptr);
				CloseHandle(pStream);
				DMibExpect(nWritten, ==, 2u);
				DMibExpect(fg_GetMode(File), ==, 0644);
				fg_SetMode(File, 0600);
				DMibExpect(fg_GetMode(File), ==, 0600);
			}
		};

		DMibTestSuite("Replaced files")
		{
			CStr Local = fg_CreateRoot("Replaced");
			NContainer::TCVector<CStr> Roots{Local};
			// The server may reject POSIX rename, exercising the fallback.
			if (CStr Share = "//localhost/" + Local.f_Left(1) + "$" + Local.f_Extract(2); CFile::fs_FileExists(Share, EFileAttrib_Directory))
				Roots.f_Insert(Share);

			CStr OthersWrite = "(A;;0x12019f;;;WD)";
			for (auto &Root : Roots)
			{
				DMibTestPath(Root.f_StartsWith("//") ? "Share" : "Local");
				CStr Target = Root / "Target";
				CStr New = Root / "New";
				auto fReset = [&]
					{
						for (CStr const &Path : {Target, New})
						{
							if (CFile::fs_FileExists(Path))
								CFile::fs_DeleteFile(Path);
						}
					}
				;
				{
					DMibTestPath("Private over open");
					fReset();
					fg_Write(Target, 0666);
					fg_Write(New, 0600);
					CFile::fs_AtomicReplaceFile(New, Target);
					DMibExpect(fg_GetMode(Target), ==, 0600);
					DMibExpect(fg_GetAcl(Target).f_Find(";;;WD)"), <, 0);
				}
				{
					DMibTestPath("Without a mode over private");
					fReset();
					fg_Write(Target, 0600);
					CFile::fs_WriteStringToFile(New, "New");
					CStr Acl = fg_GetAcl(New);
					CFile::fs_AtomicReplaceFile(New, Target);
					DMibExpect(CFile::fs_ReadStringFromFile(Target), ==, "New");
					CStr Result = fg_GetAcl(Target);
					DMibTest(DMibExpr(Result) == DMibExpr(Acl) || DMibExpr(Result.f_Find(";;;WD)")) < DMibExpr(aint(0)));
				}
				for (bool bMode : {false, true})
				{
					DMibTestPath(bMode ? "Private over an emulated link" : "Without a mode over an emulated link");
					fReset();
					fg_Write(Target, 0666);
					CFile::fs_SetAttributes(Target, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					fg_SetModeOnLink(Target, 0777);
					if (bMode)
						fg_Write(New, 0600);
					else
						CFile::fs_WriteStringToFile(New, "Test");
					CFile::fs_AtomicReplaceFile(New, Target);
					DMibExpectTrue((CFile::fs_GetAttributesOnLink(Target) & (EFileAttrib_Link | EFileAttrib_EmulatedLink)) == 0);
					if (bMode)
						DMibExpect(fg_GetMode(Target), ==, 0600);
				}
				for (bool bMode : {false, true})
				{
					for (bool bReadOnly : {false, true})
					{
						DMibTestPath("Over {} file{}"_f << (bReadOnly ? "a read-only" : "an open") << (bMode ? ", private" : ""));
						fReset();
						fg_Write(Target, 0666);
						if (bMode)
							fg_Write(New, 0600);
						else
							CFile::fs_WriteStringToFile(New, "Test");
						CStr Acl = fg_GetAcl(New);

						auto TargetW = NFile::NPlatform::fg_ConvertToWindowsPathLocal(Target);
						HANDLE pOpen = INVALID_HANDLE_VALUE;
						if (bReadOnly)
							DMibAssertTrue(SetFileAttributesW(TargetW, FILE_ATTRIBUTE_READONLY));
						else
						{
							pOpen = CreateFileW(TargetW, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
							DMibAssertTrue(pOpen != INVALID_HANDLE_VALUE);
						}
						CStr Error = fg_GetError
							(
								[&]
								{
									CFile::fs_AtomicReplaceFile(New, Target);
								}
							)
						;
						if (pOpen != INVALID_HANDLE_VALUE)
							CloseHandle(pOpen);

						DMibExpect(Error, ==, "");
						DMibExpect(fg_GetAcl(Target), ==, Acl);
						DMibExpectFalse(CFile::fs_FileExists(New));
						DMibExpect(CFile::fs_FindFiles(Root / "Target*").f_GetLen(), ==, 1u);
					}
				}
				{
					DMibTestPath("Over a running program");
					fReset();
					CStr Program = Root / "Program.exe";
					auto ProgramW = NFile::NPlatform::fg_ConvertToWindowsPathLocal(Program);
					if (CFile::fs_FileExists(Program))
						CFile::fs_DeleteFile(Program); // A previous replacement may have left Program.exe without execute permission.
					ch16 Ping[MAX_PATH + 16];
					DMibAssertTrue(GetSystemDirectoryW(Ping, MAX_PATH) != 0);
					wcscat_s(Ping, L"\\PING.EXE");
					DMibAssertTrue(CopyFileW(Ping, ProgramW, FALSE));
					fg_Write(New, 0600);
					CStr Acl = fg_GetAcl(New);

					STARTUPINFOW Startup{.cb = sizeof(Startup)};
					PROCESS_INFORMATION Process{};
					ch16 Arguments[] = L"Program -n 60 127.0.0.1";
					DMibAssertTrue(CreateProcessW(ProgramW, Arguments, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &Startup, &Process));
					CStr Error = fg_GetError
						(
							[&]
							{
								CFile::fs_AtomicReplaceFile(New, Program);
							}
						)
					;
					bool bRunning = WaitForSingleObject(Process.hProcess, 0) == WAIT_TIMEOUT;
					TerminateProcess(Process.hProcess, 0);
					WaitForSingleObject(Process.hProcess, INFINITE);
					CloseHandle(Process.hThread);
					CloseHandle(Process.hProcess);

					DMibExpect(Error, ==, "");
					DMibExpectTrue(bRunning);
					DMibExpect(CFile::fs_ReadStringFromFile(Program), ==, "Test");
					DMibExpect(fg_GetAcl(Program), ==, Acl);
				}
				for (bool bReparsePoint : {false, true})
				{
					DMibTestPath(bReparsePoint ? "Not over a directory with a reparse point that isn't a link" : "Not over a directory");
					fReset();
					fg_Write(New, 0600);
					CFile::fs_CreateDirectory(Target);
					if (bReparsePoint)
					{
						// The tag lacks the name surrogate bit, as on some cloud directories.
						REPARSE_GUID_DATA_BUFFER Data{};
						Data.ReparseTag = 0x00000F00;
						Data.ReparseDataLength = 4;
						Data.ReparseGuid = {0x6f0b8d5c, 0x3a0e, 0x4d5e, {0x9c, 0x11, 0x52, 0x7a, 0x0e, 0x44, 0x1b, 0x90}};
						HANDLE pDirectory = CreateFileW
							(
								NFile::NPlatform::fg_ConvertToWindowsPathLocal(Local / "Target") // The share can refuse to set a reparse point.
								, GENERIC_WRITE
								, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE
								, nullptr
								, OPEN_EXISTING
								, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT
								, nullptr
							)
						;
						DMibAssertTrue(pDirectory != INVALID_HANDLE_VALUE);
						DWORD nReturned = 0;
						BOOL bSet = DeviceIoControl(pDirectory, FSCTL_SET_REPARSE_POINT, &Data, REPARSE_GUID_DATA_BUFFER_HEADER_SIZE + 4, nullptr, 0, &nReturned, nullptr);
						CloseHandle(pDirectory);
						DMibAssertTrue(bSet);
					}
					CStr Error = fg_GetError
						(
							[&]
							{
								CFile::fs_AtomicReplaceFile(New, Target);
							}
						)
					;
					DMibExpect(Error, !=, "");
					DWORD Attributes = GetFileAttributesW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(Target));
					DMibExpectTrue(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY));
					DMibExpectTrue(CFile::fs_FileExists(New, EFileAttrib_File));
					DMibExpectTrue(RemoveDirectoryW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(Target)));
				}
				{
					DMibTestPath("An emulated link over a file");
					fReset();
					fg_Write(Target, 0666);
					fg_Write(New, 0644);
					CFile::fs_SetAttributes(New, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					fg_SetModeOnLink(New, 0777);
					CFile::fs_AtomicReplaceFile(New, Target);
					DMibExpectTrue((CFile::fs_GetAttributesOnLink(Target) & EFileAttrib_EmulatedLink) != 0);
					DMibExpect(fg_GetModeOnLink(Target), ==, 0777);
					DMibExpect(fg_GetAcl(Target).f_Find(OthersWrite), <, 0);
				}
				{
					DMibTestPath("A file with a stored attribute that is open");
					fReset();
					fg_Write(Target, 0644);
					CFile::fs_SetAttributes(Target, EFileAttrib_Executable);
					CFile::fs_WriteStringToFile(New, "New");
					CStr Error;
					{
						CFile OpenFile;
						OpenFile.f_Open(Target, EFileOpen_Read | EFileOpen_ShareAll);
						Error = fg_GetError
							(
								[&]
								{
									CFile::fs_AtomicReplaceFile(New, Target);
								}
							)
						;
					}
					DMibExpect(Error, ==, "");
					DMibExpect(CFile::fs_ReadStringFromFile(Target), ==, "New");
				}
				fReset();
			}
			if (IsUserAnAdmin())
			{
				DMibTestPath("A native link is replaced, not its target");
				CStr Pointed = Local / "Pointed";
				CStr Link = Local / "Link";
				CStr New = Local / "New";
				fg_Write(Pointed, 0644);
				CFile::fs_CreateSymbolicLink(Pointed, Link, EFileAttrib_File, ESymbolicLinkFlag_None);
				fg_SetModeOnLink(Link, 0777);
				fg_Write(New, 0600);
				CFile::fs_AtomicReplaceFile(New, Link);
				DMibExpectTrue((CFile::fs_GetAttributesOnLink(Link) & EFileAttrib_Link) == 0);
				DMibExpect(fg_GetMode(Link), ==, 0600);
				DMibTest(DMibExpr(fg_GetMode(Pointed)) == DMibExpr(uint32(0644)));
			}
		};

		DMibTestSuite("Listings agree with direct lookups")
		{
			CStr Short = fg_CreateRoot("Listing");
			CStr Long = Short;
			for (umint iDirectory = 0; iDirectory < 5; ++iDirectory)
				Long = Long / "A directory with a name that is long enough to get past the limit";
			for (auto &Root : {Short, Long})
			{
				DMibTestPath(Root == Long ? "Long path" : "Short path");
				CFile::fs_CreateDirectory(Root);
				fg_Write(Root / "File", 0640);
				fg_Write(Root / "Unreadable", 0);
				fg_Write(Root / "Executable", 0644);
				CFile::fs_SetAttributes(Root / "Executable", EFileAttrib_Executable);
				CFile::fs_CreateDirectory(Root / "Directory");
				fg_SetMode(Root / "Directory", 0750);
				CFile::fs_WriteStringToFile(Root / "Inherits", "Test");
				for (uint32 Mode : {0600u, 0777u, 0u})
				{
					CStr Emulated = Root / ("Emulated{nh}"_f << Mode);
					fg_Write(Emulated, 0644);
					CFile::fs_SetAttributes(Emulated, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					fg_SetModeOnLink(Emulated, Mode);
				}
				if (Root == Short)
				{
					CFile::fs_CreateSymbolicLink(Root / "Directory", Root / "DirectoryLink", EFileAttrib_Directory, ESymbolicLinkFlag_None);
					fg_SetModeOnLink(Root / "DirectoryLink", 0700);
				}

				NContainer::TCVector<CStr> Listed{Root};
				if (CStr Share = "//localhost/" + Root.f_Left(1) + "$" + Root.f_Extract(2); CFile::fs_FileExists(Share, EFileAttrib_Directory))
					Listed.f_Insert(Share);

				for (auto &Directory : Listed)
				{
					DMibTestPath(Directory.f_StartsWith("//") ? "Share" : "Local");
					umint nFound = 0;
					for (auto &Found : CFile::fs_FindFilesEx(Directory + "/*", EFileAttrib_File | EFileAttrib_Directory | EFileAttrib_Link, false, false))
					{
						CStr Name = CFile::fs_GetFile(Found.m_Path);
						if (Name.f_StartsWith("A directory with"))
							continue;

						++nFound;
						DMibTestPath(Name);
						DMibExpect(uint32(Found.m_Attribs), ==, uint32(CFile::fs_GetAttributesOnLink(Found.m_Path)));
						if (Name.f_StartsWith("Emulated"))
							DMibExpectTrue((Found.m_Attribs & EFileAttrib_EmulatedLink) != 0);
					}
					DMibExpect(nFound, ==, umint(Root == Short ? 9 : 8));
				}
			}
		};

		DMibTestSuite("A directory's mode reaches existing children")
		{
			CStr Local = fg_CreateRoot("Propagation");
			NContainer::TCVector<CStr> Roots{Local};
			if (CStr Share = "//localhost/" + Local.f_Left(1) + "$" + Local.f_Extract(2); CFile::fs_FileExists(Share, EFileAttrib_Directory))
				Roots.f_Insert(Share);

			for (auto &Root : Roots)
			{
				bool bShare = Root.f_StartsWith("//");
				DMibTestPath(bShare ? "Share" : "Local");
				CStr Directory = Root / (bShare ? "ShareDirectory" : "Directory");
				CStr File = Directory / "File";
				CStr Nested = Directory / "Nested/File";
				CStr Private = Directory / "Private";
				CFile::fs_CreateDirectory(Directory);
				fg_SetMode(Directory, 0755);
				CFile::fs_CreateDirectory(Directory / "Nested");
				CFile::fs_WriteStringToFile(File, "Test");
				CFile::fs_WriteStringToFile(Nested, "Test");
				fg_Write(Private, 0600);
				CStr PrivateAcl = fg_GetAcl(Private);

				for (uint32 Mode : {0755u, 0700u, 0705u})
				{
					DMibTestPath("{nfo}"_f << Mode);
					fg_SetMode(Directory, Mode);
					bool bOthers = (Mode & 7) != 0;
					DMibTest((DMibExpr(fg_GetAcl(File).f_Find(";;;WD)") >= 0) == DMibExpr(bOthers)));
					DMibTest((DMibExpr(fg_GetAcl(Nested).f_Find(";;;WD)") >= 0) == DMibExpr(bOthers)));
					DMibTest(DMibExpr(fg_GetAcl(Private)) == DMibExpr(PrivateAcl));
				}
			}
		};

		DMibTestSuite("A link's own permissions stay out of its target's")
		{
			CStr Root = fg_CreateRoot("LinkAndTarget");
			CStr Target = Root / "Target";
			CStr Closed = Root / "Closed";
			CStr Link = Closed / "Link";
			CFile::fs_CreateDirectory(Target);
			CFile::fs_CreateDirectory(Closed);
			CFile::fs_CreateSymbolicLink(Target, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
			{
				DMibTestPath("Follow a link that can't be read");
				CStr LinkAcl = fg_AclOnLink(Link);
				CStr ClosedAcl = fg_GetAcl(Closed);
				CStr Owner = CFile::fs_GetOwner(Target);
				fg_AclOnLink(Link, "D:P(A;;FA;;;SY)(A;;0x100000;;;WD)"); // The Everyone entry grants SYNCHRONIZE without READ_CONTROL.
				fg_SetAcl(Closed, "D:P(A;;FA;;;SY)");
				// Use a direct open as the baseline for this caller's access through the link.
				HANDLE pDirect = CreateFileW
					(
						NFile::NPlatform::fg_ConvertToWindowsPathLocal(Link)
						, READ_CONTROL
						, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE
						, nullptr
						, OPEN_EXISTING
						, FILE_FLAG_BACKUP_SEMANTICS
						, nullptr
					)
				;
				bool bWindowsFollows = pDirect != INVALID_HANDLE_VALUE;
				if (bWindowsFollows)
					CloseHandle(pDirect);
				CStr LinkError = fg_GetError
					(
						[&]
						{
							CFile::fs_GetOwnerOnLink(Link);
						}
					)
				;
				CStr Found;
				CStr Error = fg_GetError
					(
						[&]
						{
							Found = CFile::fs_GetOwner(Link);
						}
					)
				;
				fg_SetAcl(Closed, ClosedAcl);
				fg_AclOnLink(Link, LinkAcl);
				// SeBackupPrivilege can let the caller read the link's owner despite its DACL.
				if (!fg_HasBackupPrivilege())
					DMibExpect(LinkError, !=, "");
				DMibExpect(Error.f_IsEmpty(), ==, bWindowsFollows);
				DMibExpect(Found, ==, bWindowsFollows ? Owner : CStr());
			}
			if (IsUserAnAdmin())
			{
				for (bool bMode : {false, true})
				{
					DMibTestPath(bMode ? "Emulated link flags with a mode through a link" : "Emulated link flags through a link");
					CStr File = Root / (bMode ? "FileMode" : "File");
					CStr FileLink = File + "Link";
					fg_Write(File, 0600);
					CFile::fs_CreateSymbolicLink(File, FileLink, EFileAttrib_File, ESymbolicLinkFlag_None);
					fg_SetModeOnLink(FileLink, 0755);
					EFileAttrib Mode = bMode ? EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0640) : EFileAttrib_None;
					CFile::fs_SetAttributes(FileLink, EFileAttrib_Link | EFileAttrib_EmulatedLink | Mode);
					DMibExpect(fg_GetModeOnLink(File), ==, bMode ? 0640u : 0600u);
					DMibExpect(fg_GetModeOnLink(FileLink), ==, 0755u);
				}
			}
		};

		DMibTestSuite("Files created or changed through a directory link")
		{
			CStr Root = fg_CreateRoot("ThroughLink");
			for (bool bPublic : {false, true})
			{
				DMibTestPath(bPublic ? "Public directory" : "Private directory");
				CStr Directory = Root / (bPublic ? "Public" : "Private");
				CStr Link = Directory + "Link";
				CFile::fs_CreateDirectory(Directory);
				fg_SetMode(Directory, bPublic ? 0755 : 0700);
				CFile::fs_CreateSymbolicLink(Directory, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
				fg_SetModeOnLink(Link, bPublic ? 0700 : 0755);

				fg_Write(Link / "New", 0644);
				CFile::fs_WriteStringToFile(Directory / "Existing", "Test");
				fg_SetMode(Link / "Existing", 0644);
				for (CStr const &Name : {CStr("New"), CStr("Existing")})
				{
					DMibTestPath(Name);
					DMibExpect(fg_GetMode(Directory / Name), ==, 0644);
					DMibTest((DMibExpr(fg_GetAcl(Directory / Name).f_Find(";;;WD)") >= 0) == DMibExpr(bPublic)));
				}
			}
		};

		DMibTestSuite("Initial DACL when the directory can't be opened")
		{
			auto fGetInitialAcl = [](CStr const &_Path) -> CStr
				{
					NMib::NPlatform::CUnixPermissionsSecurity Security;
					EFileAttrib Attributes = EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0600);
					if (DWORD Error = Security.f_CreateForNew(NFile::NPlatform::fg_ConvertToWindowsPathLocal(_Path), Attributes))
						DMibError("Could not build the DACL for '{}' (Windows error {})"_f << _Path << uint32(Error));

					LPWSTR pString = nullptr;
					ConvertSecurityDescriptorToStringSecurityDescriptorW(&Security.m_Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &pString, nullptr);
					CStr Result = CWStr(pString);
					LocalFree(pString);

					return Result;
				}
			;
			CStr Local = fg_CreateRoot("InitialDacl") / "Missing/File";
			CStr Share = "//localhost/" + Local.f_Left(1) + "$" + Local.f_Extract(2);
			DMibExpect(fGetInitialAcl(Local).f_Find(";;;OW)"), <, 0);
			if (CFile::fs_FileExists(CFile::fs_GetPath(CFile::fs_GetPath(Share)), EFileAttrib_Directory))
				DMibExpect(fGetInitialAcl(Share).f_Find(";;;OW)"), >=, 0);
		};

		DMibTestSuite("A new file whose group isn't the expected one")
		{
			CStr Local = fg_CreateRoot("NewFileGroup");
			CStr Share = "//localhost/" + Local.f_Left(1) + "$" + Local.f_Extract(2);
			for (auto &Root : {Local, Share})
			{
				if (!IsUserAnAdmin() || !CFile::fs_FileExists(Root, EFileAttrib_Directory))
					continue;

				DMibTestPath(Root == Share ? "Share" : "Local");
				CWStr Path = NFile::NPlatform::fg_ConvertToWindowsPathLocal(Root / (Root == Share ? "Share" : "Local"));
				EFileAttrib Attributes = EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0604);
				NMib::NPlatform::CUnixPermissionsSecurity Security;
				DMibExpect(uint32(Security.f_CreateForNew(Path, Attributes)), ==, uint32(ERROR_SUCCESS));

				SECURITY_ATTRIBUTES SecurityAttributes{sizeof(SecurityAttributes), &Security.m_Descriptor, FALSE};
				constexpr DWORD c_Access = FILE_GENERIC_READ | FILE_GENERIC_WRITE;
				HANDLE pFile = CreateFileW(Path, c_Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &SecurityAttributes, CREATE_NEW, 0, nullptr);
				DMibAssertTrue(pFile != INVALID_HANDLE_VALUE);
				auto Close = g_OnScopeExit / [&]
					{
						CloseHandle(pFile);
					}
				;
				NMib::NPlatform::CUnixPermissionsFile File;
				DMibExpect(uint32(File.f_Borrow(pFile, c_Access)), ==, uint32(ERROR_SUCCESS));
				DMibExpectTrue(Security.f_IsAppliedTo(File, Attributes));

				// A server can keep the requested DACL while assigning a different group.
				SID_IDENTIFIER_AUTHORITY Authority = SECURITY_NT_AUTHORITY;
				PSID pUsers = nullptr;
				DMibAssertTrue(AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_USERS, 0, 0, 0, 0, 0, 0, &pUsers));
				DWORD Error = SetNamedSecurityInfoW(Path.f_GetStrUniqueWritable(), SE_FILE_OBJECT, GROUP_SECURITY_INFORMATION, nullptr, pUsers, nullptr, nullptr);
				FreeSid(pUsers);
				DMibExpect(uint32(Error), ==, uint32(ERROR_SUCCESS));
				DMibExpectFalse(Security.f_IsAppliedTo(File, Attributes) && "Another group");
			}
		};

		DMibTestSuite("Open an existing file with a mode")
		{
			CStr Root = fg_CreateRoot("OpenWithMode");
			CStr File = Root / "File";
			CStr Link = Root / "Link";
			auto fOpen = [&](CStr const &_Path, uint32 _Mode)
				{
					CFile OpenFile;
					EFileAttrib Mode = NMib::NPlatform::fg_UnixPermissions_FromMode(_Mode);
					OpenFile.f_Open(_Path, EFileOpen_Write | EFileOpen_DontTruncate | EFileOpen_ShareAll, EFileAttrib_UnixAttributesValid | Mode);
				}
			;
			fg_Write(File, 0644);
			fOpen(File, 0600);
			DMibExpect(fg_GetMode(File), ==, 0600);
			if (IsUserAnAdmin())
			{
				DMibTestPath("Through a link");
				CFile::fs_CreateSymbolicLink(File, Link, EFileAttrib_File, ESymbolicLinkFlag_None);
				fg_SetModeOnLink(Link, 0755);
				fOpen(Link, 0640);
				DMibExpect(fg_GetMode(File), ==, 0640);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0755);
			}
			if (IsUserAnAdmin())
			{
				DMibTestPath("Through a native link to an emulated link");
				CStr Emulated = Root / "Emulated";
				CStr Native = Root / "Native";
				fg_Write(Emulated, 0644);
				CFile::fs_SetAttributes(Emulated, EFileAttrib_Link | EFileAttrib_EmulatedLink);
				CFile::fs_CreateSymbolicLink(Emulated, Native, EFileAttrib_File, ESymbolicLinkFlag_None);
				fOpen(Native, 0666);
				DMibExpectTrue((CFile::fs_GetAttributesOnLink(Emulated) & EFileAttrib_EmulatedLink) != 0);
				DMibExpect(fg_GetModeOnLink(Emulated), ==, 0666);
				DMibExpect(fg_GetAcl(Emulated).f_Find("(A;;0x12019f;;;"), <, 0); // 0x12019f is FILE_GENERIC_READ | FILE_GENERIC_WRITE.
			}
		};

		DMibTestSuite("A link to a file with a very long path")
		{
			if (IsUserAnAdmin())
			{
				CStr Root = fg_CreateRoot("LongTarget");
				CStr Private = Root / "Private";
				CStr Link = Root / "Link";
				CFile::fs_CreateDirectory(Private);
				fg_SetMode(Private, 0700);
				CStr Directory = Private;
				while (Directory.f_GetLen() < 1100)
					Directory = Directory / "A directory with a name that makes the path longer than we can look up";
				CFile::fs_CreateDirectory(Directory);
				CStr File = Directory / "File";
				CFile::fs_WriteStringToFile(File, "Test");
				CFile::fs_CreateSymbolicLink(File, Link, EFileAttrib_File, ESymbolicLinkFlag_None);

				fg_SetMode(Link, 0644);
				DMibExpect(fg_GetMode(File), ==, 0644);
				DMibExpect(fg_GetAcl(File).f_Find(";;;WD)"), <, 0);
			}
		};

		DMibTestSuite("The root of a drive that stands for a directory")
		{
			CStr Root = fg_CreateRoot("SubstitutedDrive");
			CStr Directory = Root / "Directory";
			CFile::fs_CreateDirectory(Directory);
			fg_SetMode(Directory, 0700);

			DWORD Drives = GetLogicalDrives();
			ch16 Drive[] = L"Z:";
			while (Drive[0] >= 'D' && (Drives & (1u << (Drive[0] - 'A'))))
				--Drive[0];
			if (Drive[0] < 'D')
				return;

			CWStr Target = NFile::NPlatform::fg_ConvertToWindowsPathLocal(Directory);
			DMibAssertTrue(DefineDosDeviceW(0, Drive, Target));
			auto Remove = g_OnScopeExit / [&]
				{
					DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, Drive, Target);
				}
			;

			fg_SetMode(CStr(CWStr(Drive)) + "/", 0755);
			DMibExpect(fg_GetMode(Directory), ==, 0755);
			DMibExpect(fg_GetAcl(Directory).f_Find(";;;WD)"), >=, 0);
		};

		DMibTestSuite("Unix socket")
		{
			CStr Path = fg_CreateRoot("Socket") / "S";
			WSADATA Data;
			WSAStartup(MAKEWORD(2, 2), &Data);
			SOCKET Socket = socket(AF_UNIX, SOCK_STREAM, 0);
			auto Cleanup = g_OnScopeExit / [&]
				{
					closesocket(Socket);
					WSACleanup();
				}
			;
			// Match the SOCKADDR_UN layout without including afunix.h after Windows.h.
			struct
			{
				u_short m_Family = AF_UNIX;
				char m_Path[108]{};
			} Address;
			CStr WindowsPath = Path.f_ReplaceChar('/', '\\');
			DMibAssert(umint(WindowsPath.f_GetLen()), <, sizeof(Address.m_Path));
			NMemory::fg_MemCopy(Address.m_Path, WindowsPath.f_GetStr(), WindowsPath.f_GetLen());
			DMibAssert(bind(Socket, reinterpret_cast<sockaddr *>(&Address), sizeof(Address)), ==, 0);

			fg_SetMode(Path, 0600);
			DMibExpect(fg_GetMode(Path), ==, 0600);
			fg_SetMode(Path, 0666);
			DMibExpect(fg_GetMode(Path), ==, 0666);

			if (IsUserAnAdmin())
			{
				DMibTestPath("Through a link");
				CStr Link = Path + "Link";
				CFile::fs_CreateSymbolicLink(Path, Link, EFileAttrib_File, ESymbolicLinkFlag_None);
				fg_SetModeOnLink(Link, 0644);
				CStr Group = CFile::fs_GetGroupOnLink(Link);
				CStr Guests = fg_GetName("S-1-5-32-546");
				DMibAssert(Group, !=, Guests);

				auto fThrows = [](auto &&_fChange) -> bool
					{
						try
						{
							_fChange();
						}
						catch (CExceptionFile const &)
						{
							return true;
						}

						return false;
					}
				;
				bool bModeThrows = fThrows
					(
						[&]
						{
							fg_SetMode(Link, 0600);
						}
					)
				;
				bool bGroupThrows = fThrows
					(
						[&]
						{
							CFile::fs_SetGroup(Link, Guests);
						}
					)
				;
				DMibExpectTrue(bModeThrows);
				DMibExpectTrue(bGroupThrows);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0644);
				DMibExpect(CFile::fs_GetGroupOnLink(Link), ==, Group);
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

		DMibTestSuite(CTestCategory("A directory that only lets some accounts in") << CTestGroup("SuperUser"))
		{
			// Local Service (LS) has explicit traverse access.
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

		DMibTestSuite(CTestCategory("Permissions of a new file are only set once") << CTestGroup("SuperUser"))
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
			DMibExpect(fg_GetMode(Root / "Link"), ==, 0600);
			DMibExpectFalse(CFile::fs_FileExists(Root / "Link", EFileAttrib_EveryoneRead));
			DMibExpectTrue(CFile::fs_FileExists(Root / "Link", EFileAttrib_UserRead));
			DMibExpect(fg_GetModeOnLink(Root / "Link"), ==, 0755);

			{
				DMibTestPath("Opened as a link");
				CFile OpenLink;
				OpenLink.f_Open(Root / "Link", EFileOpen_ReadAttribs | EFileOpen_WriteAttribs | EFileOpen_ShareAll | EFileOpen_Link);
				OpenLink.f_SetAttributes(EFileAttrib_UnixAttributesValid | NMib::NPlatform::fg_UnixPermissions_FromMode(0644));
				DMibExpect(NMib::NPlatform::fg_UnixPermissions_ToMode(OpenLink.f_GetAttributes()), ==, 0644);
				DMibExpect(fg_GetMode(File), ==, 0600);
			}
			{
				DMibTestPath("Read-only in a directory that is deleted");
				CStr Directory = Root / "Deleted";
				CFile::fs_CreateDirectory(Directory);
				fg_SetMode(File, 0444);
				CFile::fs_CreateSymbolicLink(File, Directory / "Link", EFileAttrib_File, ESymbolicLinkFlag_None);
				DMibExpectTrue(SetFileAttributesW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(Directory / "Link"), FILE_ATTRIBUTE_READONLY) != 0);
				CFile::fs_DeleteDirectoryRecursive(Directory, true);
				DMibExpectFalse(CFile::fs_FileExists(Directory));
				DMibExpect(fg_GetMode(File), ==, 0444);
			}
			{
				DMibTestPath("To nothing");
				CFile::fs_DeleteFile(File);
				DMibExpect(fg_GetMode(Root / "Link"), ==, 0644);
			}
		};

		DMibTestSuite("Modes of links")
		{
			// For an absolute directory target, fs_CreateSymbolicLink can fall back to a junction.
			CStr Root = fg_CreateRoot("LinkModes");
			CStr Target = Root / "Target";
			CStr Link = Root / "Link";
			CFile::fs_CreateDirectory(Target);
			fg_Write(Target / "File", 0640);
			CFile::fs_CreateSymbolicLink(Target, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
			CStr TargetAcl = fg_GetAcl(Target);
			CStr FileAcl = fg_GetAcl(Target / "File");
			{
				DMibTestPath("Inherited");
				DMibExpect(fg_GetModeOnLink(Link), ==, 0755);
			}
			{
				DMibTestPath("Mode 0777 omits write access from the link's Everyone entry");
				fg_SetModeOnLink(Link, 0777);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0777);
				DMibExpect(fg_AclOnLink(Link).f_Find("(A;;0x1200a9;;;WD)"), >=, 0);
			}
			{
				DMibTestPath("Mode 0600");
				fg_SetModeOnLink(Link, 0600);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0600);
				DMibExpect(fg_AclOnLink(Link).f_Find(";;;WD)"), <, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(Link / "File"), ==, "Test");
			}
			{
				DMibTestPath("Mode 0644");
				fg_SetModeOnLink(Link, 0644);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0644);
				DMibExpect(fg_AclOnLink(Link).f_Find("(A;;FR;;;WD)"), >=, 0);
			}
			{
				DMibTestPath("The target keeps its permissions");
				DMibExpect(fg_GetAcl(Target), ==, TargetAcl);
				DMibExpect(fg_GetAcl(Target / "File"), ==, FileAcl);
			}
			{
				DMibTestPath("Someone else could change the link");
				CStr Open = "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)(A;;0x1200a9;;;WD)(A;;0x1301bf;;;LS)";
				DMibExpect(fg_AclOnLink(Link, Open).f_Find(";;;LS)"), >=, 0);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0755);
				CFile::fs_SetUnixAttributesRecursive(Root, NMib::NPlatform::fg_UnixPermissions_FromMode(0755), NMib::NPlatform::fg_UnixPermissions_FromMode(0755));
				DMibExpect(fg_AclOnLink(Link).f_Find(";;;LS)"), <, 0);
				DMibTest(DMibExpr(fg_GetModeOnLink(Link)) == DMibExpr(uint32(0755)));
			}
			{
				DMibTestPath("A link as the root of a recursive change");
				EFileAttrib Mode = NMib::NPlatform::fg_UnixPermissions_FromMode(0644);
				CFile::fs_SetUnixAttributesRecursive(Link, Mode, Mode);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0644);
				DMibExpectFalse(CFile::fs_SetUnixAttributesRecursive(Link, Mode, Mode));

				EFileAttrib DirectoryMode = NMib::NPlatform::fg_UnixPermissions_FromMode(0755);
				CFile::fs_SetUnixAttributesRecursive(Link, Mode, DirectoryMode, true);
				DMibExpect(fg_GetMode(Target), ==, 0755);
				DMibExpectFalse(CFile::fs_SetUnixAttributesRecursive(Link, Mode, DirectoryMode, true));
			}
			{
				DMibTestPath("Without a target");
				CFile::fs_DeleteDirectoryRecursive(Target);
				fg_SetModeOnLink(Link, 0711);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0711);
				DMibExpect(fg_GetMode(Link), ==, 0711);
			}
			{
				DMibTestPath("Emulated");
				CStr EmulatedRoot = fg_CreateRoot("EmulatedLinkModes");
				CStr Emulated = EmulatedRoot / "Link";
				fg_Write(Emulated, 0644);
				CFile::fs_SetAttributes(Emulated, EFileAttrib_Link | EFileAttrib_EmulatedLink);
				fg_SetModeOnLink(Emulated, 0666);
				DMibExpect(fg_GetModeOnLink(Emulated), ==, 0666);
				DMibExpect(fg_GetMode(Emulated), ==, 0777);

				CStr OthersWrite = "(A;;0x12019f;;;";
				DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
				fg_Write(EmulatedRoot / "Ordinary", 0666);
				DMibExpect(fg_GetAcl(EmulatedRoot / "Ordinary").f_Find(OthersWrite), >=, 0);

				{
					DMibTestPath("Emulated link flag survives mode 0000");
					fg_SetModeOnLink(Emulated, 0);
					DMibExpectTrue((CFile::fs_GetAttributesOnLink(Emulated) & EFileAttrib_EmulatedLink) != 0);
					fg_SetModeOnLink(Emulated, 0666);
					DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
					DMibExpect(fg_GetModeOnLink(Emulated), ==, 0666);
				}
				{
					DMibTestPath("Without attribute emulation");
					CFile::CSetAttributeEmulationScope NoEmulation(false);
					auto Restore = g_OnScopeExit / [&]
						{
							NoEmulation.f_Suspend(); // The destructor doesn't restore the setting.
						}
					;
					fg_SetModeOnLink(Emulated, 0666);
					DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
				}
				{
					DMibTestPath("Without OnLink");
					// fs_SetAttributes replaces the stored flags.
					EFileAttrib LinkAttributes = EFileAttrib_Link | EFileAttrib_EmulatedLink | EFileAttrib_UnixAttributesValid;
					CFile::fs_SetAttributes(Emulated, LinkAttributes);
					CFile::fs_SetAttributes(Emulated, LinkAttributes | NMib::NPlatform::fg_UnixPermissions_FromMode(0666));
					DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
				}
				{
					DMibTestPath("Recursive");
					constexpr EFileAttrib c_Nothing = EFileAttrib_None;
					EFileAttrib DirectoryMode = NMib::NPlatform::fg_UnixPermissions_FromMode(0755);
					CFile::fs_SetUnixAttributesRecursive(EmulatedRoot, c_Nothing, DirectoryMode);
					CFile::fs_SetUnixAttributesRecursive(EmulatedRoot, NMib::NPlatform::fg_UnixPermissions_FromMode(0666), DirectoryMode, true);
					DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
					DMibExpect(fg_GetMode(EmulatedRoot / "Ordinary"), ==, 0666);
				}
				{
					DMibTestPath("Emulated link flag survives a recursive mode change under a directory set to 0111");
					CStr Directory = EmulatedRoot / "Closed";
					CStr New = Directory / "Link";
					CFile::fs_CreateDirectory(Directory);
					CFile::fs_WriteStringToFile(New, "Target");
					CStr Inherited = fg_GetAcl(New);
					CFile::fs_SetAttributes(New, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					DMibExpect(fg_GetAcl(New), ==, Inherited);
					CFile::fs_SetUnixAttributesRecursive(Directory, EFileAttrib_None, NMib::NPlatform::fg_UnixPermissions_FromMode(0111));
					DMibExpectTrue((CFile::fs_GetAttributesOnLink(New) & EFileAttrib_EmulatedLink) != 0);
					fg_SetMode(Directory, 0755);
				}
				{
					DMibTestPath("In a directory with a mode");
					CStr Directory = EmulatedRoot / "WithMode";
					CStr New = Directory / "Link";
					CFile::fs_CreateDirectory(Directory);
					fg_SetMode(Directory, 0700);
					CFile::fs_WriteStringToFile(New, "Target");
					CStr Inherited = fg_GetAcl(New);
					CFile::fs_SetAttributes(New, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					DMibExpect(fg_GetAcl(New), ==, Inherited);
				}
				{
					DMibTestPath("From a file with a mode");
					CStr Converted = EmulatedRoot / "Converted";
					fg_Write(Converted, 0666);
					CFile::fs_SetAttributes(Converted, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					DMibExpect(fg_GetAcl(Converted).f_Find(OthersWrite), <, 0);
					DMibExpect(fg_GetModeOnLink(Converted), ==, 0666);
				}
				{
					DMibTestPath("An emulated directory link gets the file mode with _bFollowLinks set");
					CStr Directory = EmulatedRoot / "DirectoryLink";
					CFile::fs_WriteStringToFile(Directory, "Target");
					CFile::fs_SetAttributes(Directory, EFileAttrib_Link | EFileAttrib_EmulatedLink | EFileAttrib_Directory);
					EFileAttrib FileMode = NMib::NPlatform::fg_UnixPermissions_FromMode(0600);
					EFileAttrib DirectoryMode = NMib::NPlatform::fg_UnixPermissions_FromMode(0755);
					CFile::fs_SetUnixAttributesRecursive(Directory, FileMode, DirectoryMode, true);
					DMibExpect(fg_GetModeOnLink(Directory), ==, 0600);
					DMibExpectFalse(CFile::fs_SetUnixAttributesRecursive(Directory, FileMode, DirectoryMode, true));

					fg_SetModeOnLink(Directory, 0);
					constexpr EFileAttrib c_Flags = EFileAttrib_Link | EFileAttrib_EmulatedLink | EFileAttrib_Directory;
					DMibExpectTrue((CFile::fs_GetAttributesOnLink(Directory) & c_Flags) == c_Flags);

					fg_SetModeOnLink(Directory, 0600);
					CFile::fs_SetAttributes(Directory, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					fg_SetModeOnLink(Directory, 0);
					DMibTest(DMibExpr(CFile::fs_GetAttributesOnLink(Directory) & c_Flags) == DMibExpr(EFileAttrib_Link | EFileAttrib_EmulatedLink));
				}
				fg_SetRootAcl(EmulatedRoot);
				fg_SetMode(EmulatedRoot / "Ordinary", 0666);
				{
					DMibTestPath("No longer a link");
					fg_SetModeOnLink(Emulated, 0666);
					CFile::fs_SetAttributes(Emulated, EFileAttrib_Executable);
					DMibExpect(fg_GetMode(Emulated), ==, 0666);
					DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), >=, 0);
				}
				if (IsUserAnAdmin())
				{
					DMibTestPath("Through a native link");
					CStr Native = EmulatedRoot / "Native";
					CFile::fs_SetAttributes(Emulated, EFileAttrib_Link | EFileAttrib_EmulatedLink);
					CFile::fs_CreateSymbolicLink(Emulated, Native, EFileAttrib_File, ESymbolicLinkFlag_None);
					fg_SetModeOnLink(Emulated, 0666);
					CStr Users = fg_GetName("S-1-5-32-545");
					CFile::fs_SetGroup(Native, Users);
					DMibExpect(CFile::fs_GetGroup(Emulated), ==, Users);
					DMibExpect(CFile::fs_GetGroupOnLink(Native), !=, Users);
					CFile::fs_SetUnixAttributesRecursive(Native, NMib::NPlatform::fg_UnixPermissions_FromMode(0646), EFileAttrib_None, true);
					DMibExpect(fg_GetModeOnLink(Native), ==, 0646);
					{
						DMibTestPath("Recursive");
						DMibExpect(fg_GetModeOnLink(Emulated), ==, 0646);
						DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
					}
					fg_SetModeOnLink(Emulated, 0666);
					DMibExpect(fg_GetAcl(Emulated).f_Find(OthersWrite), <, 0);
					DMibExpect(fg_GetModeOnLink(Emulated), ==, 0666);
				}
				{
					DMibTestPath("Ordinary file with a stored attribute");
					CStr Executable = EmulatedRoot / "Executable";
					fg_Write(Executable, 0644);
					CFile::fs_SetAttributes(Executable, EFileAttrib_Executable);
					fg_SetModeOnLink(Executable, 0100);
					fg_SetModeOnLink(Executable, 0666);
					DMibExpect(fg_GetModeOnLink(Executable), ==, 0666);
					DMibExpect(fg_GetAcl(EmulatedRoot / "Ordinary"), ==, fg_GetAcl(Executable));
				}
			}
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

		DMibTestSuite("A path from the parent of the current directory")
		{
			CStr Root = fg_CreateRoot("Parent");
			CFile::fs_CreateDirectory(Root / "Current");
			fg_Write(Root / "File", 0644);
			fg_Write(Root / "Current/File", 0644);

			CStr Previous = CFile::fs_GetCurrentDirectory();
			CFile::fs_SetCurrentDirectory(Root / "Current");
			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_SetCurrentDirectory(Previous);
				}
			;
			fg_SetMode("../File", 0600);
			DMibExpect(fg_GetMode(Root / "File"), ==, 0600);
			DMibExpect(fg_GetMode(Root / "Current/File"), ==, 0644);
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

			{
				DMibTestPath("Other permissions");
				CFile::fs_SetUnixAttributesRecursive(Root, NMib::NPlatform::fg_UnixPermissions_FromMode(0600), NMib::NPlatform::fg_UnixPermissions_FromMode(0755));
				DMibExpect(fg_GetMode(File), ==, 0600);
				DMibExpect(CFile::fs_GetAttributes(File) & ~EFileAttrib_AllUnixPermissions, ==, Attributes & ~EFileAttrib_AllUnixPermissions);
			}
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

			{
				DMibTestPath("Without its permissions");
				CStr ReadOnly = Root / "ReadOnly";
				fg_Write(ReadOnly, 0444);
				CFile::fs_SetAttributes(ReadOnly, CFile::fs_GetAttributes(ReadOnly) | EFileAttrib_Executable);
				DMibExpectTrue((CFile::fs_GetAttributes(ReadOnly) & EFileAttrib_Executable) != 0);
				DMibExpect(fg_GetMode(ReadOnly), ==, 0444);
			}
			{
				DMibTestPath("Stored executable attribute with mode 0100");
				CStr Unreadable = Root / "Unreadable";
				CFile::fs_WriteStringToFile(Unreadable, "Test");
				CFile::fs_SetAttributes(Unreadable, EFileAttrib_UnixAttributesValid | EFileAttrib_Executable | EFileAttrib_UserExecute);
				DMibExpect(fg_GetMode(Unreadable), ==, 0100);
				NMib::NPlatform::fg_UnixPermissions_Set(NFile::NPlatform::fg_ConvertToWindowsPathLocal(Unreadable), NMib::NPlatform::fg_UnixPermissions_FromMode(0600));
				DMibExpectTrue((CFile::fs_GetAttributes(Unreadable) & EFileAttrib_Executable) != 0);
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

		DMibTestSuite(CTestCategory("Owner and group") << CTestGroup("SuperUser"))
		{
			CStr const Administrators = fg_GetName("S-1-5-32-544");
			CStr const Users = fg_GetName("S-1-5-32-545");
			CStr const LocalService = fg_GetName("S-1-5-19");
			CStr const NetworkService = fg_GetName("S-1-5-20");

			CStr Root = fg_CreateRoot("Owner");
			CStr File = Root / "File";
			fg_Write(File, 0640);

			{
				DMibTestPath("Names");
				DMibExpect(CFile::fs_GetOwner(File), ==, Administrators);

				CStr Taken = Root / "Taken";
				CFile::fs_WriteStringToFile(Taken, "Test");
				CStr Sid = fg_TakeOwnership(Taken);
				CStr User = NMib::fg_GetSys()->f_GetEnvironmentVariable("USERNAME");
				CStr Domain = NMib::fg_GetSys()->f_GetEnvironmentVariable("USERDOMAIN");
				CStr FullName = "{}\\{}"_f << Domain << User;
				if (Domain != NMib::fg_GetSys()->f_GetEnvironmentVariable("COMPUTERNAME"))
					User = FullName;
				DMibExpect(CFile::fs_GetOwner(Taken), ==, User);

				NContainer::TCSet<CStr> Names;
				for (auto &Name : {User, FullName, Sid})
					Names[Name]; // User and FullName can coincide for domain accounts.
				for (auto &Name : Names)
				{
					DMibTestPath(Name);
					CFile::fs_SetOwner(Taken, Administrators);
					DMibExpect(CFile::fs_GetOwner(Taken), ==, Administrators);
					CFile::fs_SetOwner(Taken, Name);
					DMibExpect(CFile::fs_GetOwner(Taken), ==, User);
				}
			}
			{
				DMibTestPath("Permissions follow the owner");
				CFile::fs_SetOwner(File, LocalService);
				DMibExpect(CFile::fs_GetOwner(File), ==, LocalService);
				DMibExpect(fg_GetMode(File), ==, 0640);
				DMibExpect(fg_GetAcl(File).f_Find(";;;LS)"), >=, 0);
			}
			{
				DMibTestPath("Permissions follow the group");
				CFile::fs_SetGroup(File, Users);
				DMibExpect(CFile::fs_GetGroup(File), ==, Users);
				DMibExpect(CFile::fs_GetOwner(File), ==, LocalService);
				DMibExpect(fg_GetMode(File), ==, 0640);
				DMibExpect(fg_GetAcl(File).f_Find("(A;;FR;;;BU)"), >=, 0);
			}
			{
				DMibTestPath("Owner entry changes from Local Service to Network Service");
				CFile::fs_SetOwner(File, NetworkService);
				DMibExpect(fg_GetAcl(File).f_Find(";;;LS)"), <, 0);
				DMibExpect(fg_GetAcl(File).f_Find(";;;NS)"), >=, 0);
				DMibExpect(fg_GetMode(File), ==, 0640);
			}
			{
				DMibTestPath("All modes");
				CStr Directory = Root / "Modes";
				CFile::fs_CreateDirectory(Directory);
				umint nWrong = 0;
				for (uint32 Mode = 0; Mode <= 0777; ++Mode)
				{
					for (auto &Path : {File, Directory})
					{
						fg_SetMode(Path, Mode);
						CFile::fs_SetOwner(Path, LocalService);
						CFile::fs_SetGroup(Path, Users);
						if (fg_GetMode(Path) != Mode)
							++nWrong;
						CFile::fs_SetOwner(Path, Administrators);
						CFile::fs_SetGroup(Path, Administrators);
						if (fg_GetMode(Path) != Mode)
							++nWrong;
					}
				}
				DMibExpect(nWrong, ==, 0);
			}
			{
				DMibTestPath("Without permissions of its own");
				CStr Inherits = Root / "Inherits";
				CFile::fs_WriteStringToFile(Inherits, "Test");
				CFile::fs_SetOwner(Inherits, LocalService);
				DMibExpect(fg_GetMode(Inherits) & 0700, ==, 0700);
				DMibExpect(fg_GetAcl(Inherits).f_Find(";;;LS)"), >=, 0);
			}
			{
				DMibTestPath("Open file");
				CFile OpenFile;
				OpenFile.f_Open(File, EFileOpen_Write | EFileOpen_DontTruncate | EFileOpen_ShareAll);
				OpenFile.f_SetOwner(LocalService);
				OpenFile.f_SetGroup(Users);
				DMibExpect(CFile::fs_GetOwner(File), ==, LocalService);
				DMibExpect(CFile::fs_GetGroup(File), ==, Users);
			}
			{
				DMibTestPath("Open file that was renamed");
				CStr Before = Root / "Before";
				CStr After = Root / "After";
				CFile::fs_WriteStringToFile(Before, "Test");
				CFile OpenFile;
				OpenFile.f_Open(Before, EFileOpen_Write | EFileOpen_DontTruncate | EFileOpen_ShareAll);
				CFile::fs_RenameFile(Before, After);
				CFile::fs_WriteStringToFile(Before, "Test");
				OpenFile.f_SetOwner(LocalService);
				OpenFile.f_SetGroup(Users);
				DMibExpect(CFile::fs_GetOwner(After), ==, LocalService);
				DMibExpect(CFile::fs_GetGroup(After), ==, Users);
				DMibExpect(CFile::fs_GetOwner(Before), ==, Administrators);
			}
			{
				DMibTestPath("Path that names a different file than the open one");
				CStr Replacement = Root / "Replacement";
				CFile::fs_WriteStringToFile(Replacement, "Test");
				CStr Owner = CFile::fs_GetOwner(Replacement);
				CWStr File16 = NFile::NPlatform::fg_ConvertToWindowsPathLocal(File);
				CWStr Replacement16 = NFile::NPlatform::fg_ConvertToWindowsPathLocal(Replacement);
				HANDLE pOpen = CreateFileW(File16, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
				DMibAssertTrue(pOpen != INVALID_HANDLE_VALUE);
				auto Close = g_OnScopeExit / [&]
					{
						CloseHandle(pOpen);
					}
				;
				using enum NMib::NPlatform::EUnixPermissionsClass;
				// Simulate replacement between path lookup and reopening.
				DWORD Error = NMib::NPlatform::fg_UnixPermissions_SetAccount(Replacement16, false, mc_User, LocalService, pOpen);
				DMibExpect(uint32(Error), ==, uint32(NMib::NPlatform::gc_UnixPermissions_DifferentFile));
				DMibExpect(CFile::fs_GetOwner(Replacement), ==, Owner);
				Error = NMib::NPlatform::fg_UnixPermissions_SetAccount(File16, false, mc_User, LocalService, pOpen);
				DMibExpect(uint32(Error), ==, uint32(ERROR_SUCCESS));
			}
			{
				DMibTestPath("Manifest of a directory whose owner can't be read");
				CStr Tree = Root / "Manifest";
				CStr Hidden = Tree / "Directory";
				CFile::fs_CreateDirectory(Hidden);
				CFile::fs_SetOwner(Hidden, LocalService);
				// The Administrators entry grants directory listing but omits READ_CONTROL.
				fg_SetAcl(Hidden, "D:P(A;;0x1000a9;;;BA)");
				CDirectoryManifestConfig Config;
				Config.m_Root = Tree;
				auto Manifest = CDirectoryManifest::fs_GetManifest
					(
						Config
						, []
						{
						}
					)
				;
				auto *pDirectory = Manifest.m_Files.f_FindEqual("Directory");
				DMibAssertTrue(pDirectory != nullptr);
				// SeBackupPrivilege may allow reading the security descriptor despite the DACL.
				if (!fg_HasBackupPrivilege())
				{
					DMibExpect(pDirectory->m_Owner, ==, "");
					DMibExpect(pDirectory->m_Group, ==, "");
					DMibExpect(NMib::NPlatform::fg_UnixPermissions_ToMode(pDirectory->m_Attributes), ==, 0700);
				}
			}
			{
				DMibTestPath("Recursive owner change preserves mode 0000");
				CStr Tree = Root / "Nobody";
				CFile::fs_CreateDirectory(Tree);
				CFile::fs_WriteStringToFile(Tree / "File", "Test");
				fg_TakeOwnership(Tree);
				fg_TakeOwnership(Tree / "File");
				fg_SetMode(Tree, 0);
				DMibExpect(fg_GetMode(Tree / "File"), ==, 0);
				CFile::fs_SetOwnerRecursive(Tree, LocalService);
				DMibTest(DMibExpr(fg_GetMode(Tree / "File")) == DMibExpr(uint32(0)));
			}
			{
				DMibTestPath("Recursive with an inherited list that can't be read");
				CStr Tree = Root / "Unreadable";
				CFile::fs_CreateDirectory(Tree);
				// Only the Local Service entry propagates to children.
				fg_SetAcl(Tree, "D:P(A;;FA;;;BA)(A;OICIIO;FR;;;LS)");
				CStr Inherits = Tree / "File";
				CFile::fs_WriteStringToFile(Inherits, "Test");
				CFile::fs_SetOwner(Inherits, LocalService);
				fg_SetAcl(Inherits, "D:(A;ID;FR;;;LS)");
				CFile::fs_SetOwnerRecursive(Tree, NetworkService);
				DMibExpect(CFile::fs_GetOwner(Inherits), ==, NetworkService);
				DMibExpect(fg_GetMode(Inherits) & 0400, ==, 0400);
			}
			if (CStr Current = CFile::fs_GetCurrentDirectory() + "/"; Root.f_StartsWith(Current))
			{
				DMibTestPath("Long relative path");
				CStr Directory = Root / "Long";
				for (umint iDirectory = 0; iDirectory < 5; ++iDirectory)
					Directory = Directory / "A directory with a name that is long enough to get past the limit";
				CFile::fs_CreateDirectory(Directory);
				CStr Relative = (Directory / "File").f_Extract(Current.f_GetLen());
				CFile::fs_WriteStringToFile(Relative, "Test");
				CFile::fs_SetOwner(Relative, LocalService);
				CFile::fs_SetGroup(Relative, Users);
				DMibExpect(CFile::fs_GetOwner(Relative), ==, LocalService);
				DMibExpect(CFile::fs_GetGroup(Relative), ==, Users);
				DMibExpect(CFile::fs_GetOwnerOnLink(Relative), ==, LocalService);
			}
			{
				DMibTestPath("Group of a file of someone else");
				CStr Delegated = Root / "Delegated";
				CFile::fs_WriteStringToFile(Delegated, "Test");
				CFile::fs_SetOwner(Delegated, LocalService);
				// The Everyone entry grants WRITE_DAC but omits WRITE_OWNER.
				fg_SetAcl(Delegated, "D:P(A;;FA;;;SY)(A;;FRWD;;;WD)");
				CStr Acl = fg_GetAcl(Delegated);
				CStr Error;
				fg_RunNotElevated
					(
						[&]
						{
							Error = fg_GetError
								(
									[&]
									{
										CFile::fs_SetGroup(Delegated, Users);
									}
								)
							;
						}
					)
				;
				DMibExpect(Error, !=, "");
				DMibExpect(fg_GetAcl(Delegated), ==, Acl);
			}
			{
				DMibTestPath("Errors");
				CStr Missing = Root / "Missing";
				DMibExpect
					(
						fg_GetError
						(
							[&]
							{
								CFile::fs_SetOwner(File, "MalterlibNoSuchAccount");
							}
						)
						, !=
						, ""
					)
				;
				DMibExpect
					(
						fg_GetError
						(
							[&]
							{
								CFile::fs_SetGroup(File, "");
							}
						)
						, !=
						, ""
					)
				;
				DMibExpect
					(
						fg_GetError
						(
							[&]
							{
								CFile::fs_SetOwner(Missing, LocalService);
							}
						)
						, !=
						, ""
					)
				;
				DMibExpect
					(
						fg_GetError
						(
							[&]
							{
								CFile::fs_GetOwner(Missing);
							}
						)
						, !=
						, ""
					)
				;
				DMibExpect(CFile::fs_GetOwner(File), ==, LocalService);
				DMibExpect(CFile::fs_GetGroup(File), ==, Users);
			}
			{
				DMibTestPath("Links");
				CStr Target = Root / "Target";
				CStr Link = Root / "Link";
				fg_Write(Target, 0600);
				CFile::fs_CreateSymbolicLink(Target, Link, EFileAttrib_File, ESymbolicLinkFlag_None);

				CFile::fs_SetOwnerOnLink(Link, LocalService);
				CFile::fs_SetGroupOnLink(Link, Users);
				DMibExpect(CFile::fs_GetOwnerOnLink(Link), ==, LocalService);
				DMibExpect(CFile::fs_GetGroupOnLink(Link), ==, Users);
				DMibExpect(CFile::fs_GetOwner(Link), ==, Administrators);
				DMibExpect(fg_AclOnLink(Link).f_Find(";;;LS)"), >=, 0);
			}
			{
				DMibTestPath("The link keeps mode 0777 and loses the previous owner's DACL entry");
				CStr Target = Root / "Target";
				CStr Taken = Root / "TakenLink";
				CFile::fs_CreateSymbolicLink(Target, Taken, EFileAttrib_File, ESymbolicLinkFlag_None);
				CFile::fs_SetOwnerOnLink(Taken, LocalService);
				fg_SetModeOnLink(Taken, 0777);
				CFile::fs_SetOwnerOnLink(Taken, Administrators);
				DMibExpect(fg_AclOnLink(Taken).f_Find(";;;LS)"), <, 0);
				DMibExpect(fg_GetModeOnLink(Taken), ==, 0777);
				DMibExpect(fg_AclOnLink(Taken).f_Find("(A;;0x1200a9;;;WD)"), >=, 0);
				DMibExpect(fg_GetMode(Target), ==, 0600);
			}
			{
				DMibTestPath("Through a link");
				CStr Target = Root / "Target";
				CStr Link = Root / "Link";
				CFile::fs_SetOwner(Link, NetworkService);
				DMibExpect(CFile::fs_GetOwner(Target), ==, NetworkService);
				DMibExpect(CFile::fs_GetOwnerOnLink(Link), ==, LocalService);
				DMibExpect(fg_GetMode(Target), ==, 0600);
			}
			{
				DMibTestPath("Not a link");
				CStr NoLink = Root / "NoLink";
				fg_Write(NoLink, 0600);
				CFile::fs_SetOwnerOnLink(NoLink, LocalService);
				DMibExpect(CFile::fs_GetOwner(NoLink), ==, LocalService);
				DMibExpect(fg_GetAcl(NoLink).f_Find(";;;LS)"), >=, 0);
				DMibExpect(fg_GetMode(NoLink), ==, 0600);
			}
			{
				DMibTestPath("Everyone as the group");
				CStr EveryoneGroup = Root / "EveryoneGroup";
				fg_Write(EveryoneGroup, 0644);
				CFile::fs_SetGroup(EveryoneGroup, "S-1-1-0");
				DMibExpect(fg_GetMode(EveryoneGroup), ==, 0644);
				CFile::fs_SetGroup(EveryoneGroup, Users);
				DMibExpect(fg_GetAcl(EveryoneGroup).f_Find("(A;;FR;;;WD)"), >=, 0);
			}
			{
				DMibTestPath("A list without root");
				CStr NoRoot = Root / "NoRoot";
				CFile::fs_WriteStringToFile(NoRoot, "Test");
				CFile::fs_SetOwner(NoRoot, LocalService);
				fg_SetAcl(NoRoot, "D:P(A;;FA;;;LS)");
				CFile::fs_SetOwner(NoRoot, Administrators);
				DMibExpect(CFile::fs_GetOwner(NoRoot), ==, Administrators);
			}
			{
				DMibTestPath("Recursive when the owner of a directory loses it");
				CStr Tree = Root / "Taken back";
				CFile::fs_CreateDirectory(Tree);
				fg_SetMode(Tree, 0700);
				CFile::fs_SetOwner(Tree, LocalService);
				fg_Write(Tree / "File", 0644);
				DMibExpect(fg_GetAcl(Tree / "File").f_Find(";;;LS)"), >=, 0);

				CFile::fs_SetOwnerRecursive(Tree, Administrators);
				DMibExpect(fg_GetAcl(Tree / "File").f_Find(";;;LS)"), <, 0);
				DMibExpect(fg_GetMode(Tree / "File"), ==, 0644);
			}
			{
				DMibTestPath("Recursive with a list without root");
				CStr Tree = Root / "WithoutRoot";
				CFile::fs_CreateDirectory(Tree);
				fg_SetMode(Tree, 0755);
				CStr NoRoot = Tree / "File";
				CFile::fs_WriteStringToFile(NoRoot, "Test");
				CFile::fs_SetOwner(NoRoot, LocalService);
				fg_SetAcl(NoRoot, "D:P(A;;FA;;;LS)");
				CFile::fs_SetOwnerRecursive(Tree, NetworkService);
				DMibExpect(CFile::fs_GetOwner(NoRoot), ==, NetworkService);
				DMibExpect(fg_GetMode(NoRoot), ==, 0700);
			}
			{
				DMibTestPath("Recursive when only a file changes");
				CStr Tree = Root / "OneFile";
				CFile::fs_CreateDirectory(Tree);
				for (ch8 const *pName : {"A", "B", "C"})
					CFile::fs_WriteStringToFile(Tree / pName, "Test");
				CFile::fs_SetOwner(Tree / "B", LocalService);
				CStr Acl = fg_GetAcl(Tree / "C");
				DMibExpectTrue(CFile::fs_SetOwnerRecursive(Tree, Administrators));
				DMibExpect(CFile::fs_GetOwner(Tree / "B"), ==, Administrators);
				DMibExpect(fg_GetAcl(Tree / "C"), ==, Acl);
			}
			{
				DMibTestPath("Recursive beside a directory that changes");
				CStr Tree = Root / "Beside";
				CStr Changes = Tree / "A";
				CStr Stays = Tree / "B";
				CFile::fs_CreateDirectory(Changes);
				CFile::fs_CreateDirectory(Stays);
				fg_SetAcl(Stays, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;LS)(A;OICI;FRFX;;;NS)");
				CFile::fs_WriteStringToFile(Stays / "File", "Test");
				CFile::fs_SetOwner(Changes, LocalService);
				CStr DirectoryAcl = fg_GetAcl(Stays);
				CStr FileAcl = fg_GetAcl(Stays / "File");
				DMibExpectTrue(CFile::fs_SetOwnerRecursive(Tree, Administrators));
				DMibExpect(CFile::fs_GetOwner(Changes), ==, Administrators);
				DMibExpect(fg_GetAcl(Stays), ==, DirectoryAcl);
				DMibExpect(fg_GetAcl(Stays / "File"), ==, FileAcl);
			}
			{
				DMibTestPath("Recursive with a file that its owner can't write");
				CStr Tree = Root / "Unchangeable";
				CFile::fs_CreateDirectory(Tree);
				CStr Key = Tree / "A";
				CFile::fs_WriteStringToFile(Key, "Test");
				CFile::fs_WriteStringToFile(Tree / "B", "Test");
				CStr User = fg_TakeOwnership(Key);
				fg_SetAcl(Key, "D:P(A;;FR;;;{})"_f << User);
				CStr Owner = CFile::fs_GetOwner(Key);
				DMibExpect(fg_GetMode(Key), ==, 0400);
				DMibExpect
					(
						fg_GetError
						(
							[&]
							{
								CFile::fs_SetOwnerRecursive(Tree, Owner);
							}
						)
						, ==
						, ""
					)
				;
				uint32 NewMode = fg_GetMode(Key);
				DMibExpect(NewMode, ==, 0400);
				DMibExpect(CFile::fs_GetOwner(Key), ==, Owner);
				DMibExpect(CFile::fs_GetOwner(Tree / "B"), ==, Owner);
			}
			{
				DMibTestPath("Stored attribute of a file that someone else owns");
				CStr File = Root / "GroupWrites";
				CFile::fs_WriteStringToFile(File, "Test");
				CFile::fs_SetOwner(File, LocalService);
				CFile::fs_SetGroup(File, Users);
				fg_SetMode(File, 0460);
				CStr Acl = fg_GetAcl(File);
				CStr Error;
				fg_RunNotElevated
					(
						[&]
						{
							Error = fg_GetError
								(
									[&]
									{
										CFile::fs_SetAttributes(File, CFile::fs_GetAttributes(File) | EFileAttrib_Executable);
									}
								)
							;
						}
					)
				;
				DMibExpect(Error, ==, "");
				DMibExpectTrue((CFile::fs_GetAttributes(File) & EFileAttrib_Executable) != 0);
				DMibExpect(fg_GetAcl(File), ==, Acl);
			}
			{
				DMibTestPath("Permissions of a file that someone else owns");
				CStr File = Root / "SomeoneElses";
				CFile::fs_WriteStringToFile(File, "Test");
				CFile::fs_SetOwner(File, LocalService);
				fg_SetAcl(File, "D:P(A;;FA;;;WD)");
				CStr Acl = fg_GetAcl(File);
				CStr Error;
				fg_RunNotElevated
					(
						[&]
						{
							Error = fg_GetError
								(
									[&]
									{
										fg_SetMode(File, 0600);
									}
								)
							;
						}
					)
				;
				DMibExpect(Error, !=, "");
				DMibExpect(fg_GetAcl(File), ==, Acl);
				fg_SetMode(File, 0600);
				DMibExpect(fg_GetMode(File), ==, 0600);
			}
			{
				DMibTestPath("Recursive with another name of the same account");
				CStr Tree = Root / "SameAccount";
				CFile::fs_CreateDirectory(Tree);
				CFile::fs_WriteStringToFile(Tree / "File", "Test");
				CFile::fs_SetOwnerRecursive(Tree, LocalService);
				CStr Acl = "D:P(A;;FA;;;BA)(A;;FA;;;LS)(A;;FR;;;BU)(A;;FR;;;NS)";
				fg_SetAcl(Tree / "File", Acl);
				Acl = fg_GetAcl(Tree / "File");
				DMibExpectFalse(CFile::fs_SetOwnerRecursive(Tree, "S-1-5-19"));
				DMibExpect(fg_GetAcl(Tree / "File"), ==, Acl);
			}
			for (ch8 const *pSuffix : {"/", "/../Written", "/.", "//?/", "C:"})
			{
				DMibTestPath("Recursive with the path form '{}'"_f << pSuffix);
				CStr Tree = Root / "Written";
				CStr GivenTree = Tree + pSuffix;
				if (CStr(pSuffix) == "//?/")
					GivenTree = pSuffix + Tree;
				else if (CStr(pSuffix) == "C:")
					GivenTree = Tree.f_Left(1).f_UpperCase() + Tree.f_Extract(1);
				CFile::fs_CreateDirectory(Tree / "a1");
				CFile::fs_CreateDirectory(Tree / "b1");
				for (ch8 const *pName : {"1.txt", "2.txt", "a1/File", "b1/File"})
				{
					CFile::fs_WriteStringToFile(Tree / pName, "Test");
					CFile::fs_SetOwner(Tree / pName, Administrators);
				}
				CFile::fs_SetOwner(Tree, LocalService);
				fg_SetMode(Tree, 0700);
				CStr File = Tree / "Readable";
				fg_Write(File, 0644);
				DMibExpect(fg_GetAcl(File).f_Find(";;;LS)"), >=, 0);

				CFile::fs_SetOwnerRecursive(GivenTree, Administrators);
				DMibExpect(fg_GetAcl(File).f_Find(";;;LS)"), <, 0);

				CFile::fs_SetOwnerRecursive(GivenTree, LocalService);
				umint nWrong = 0;
				for (ch8 const *pName : {"1.txt", "2.txt", "a1", "b1", "a1/File", "b1/File", "Readable"})
				{
					if (CFile::fs_GetOwner(Tree / pName) != LocalService)
						++nWrong;
				}
				DMibExpect(nWrong, ==, 0);
				CFile::fs_DeleteDirectoryRecursive(Tree);
			}
			{
				DMibTestPath("Recursive ownership with a directory and a link to it in the same tree");
				CStr Tree = Root / "Linked";
				CStr Directory = Tree / "B";
				CFile::fs_CreateDirectory(Directory);
				CFile::fs_CreateSymbolicLink(Directory, Tree / "A", EFileAttrib_Directory, ESymbolicLinkFlag_None);
				fg_SetMode(Directory, 0700);
				CFile::fs_SetOwner(Directory, LocalService);
				fg_Write(Directory / "File", 0644);
				DMibExpect(fg_GetAcl(Directory / "File").f_Find(";;;LS)"), >=, 0);

				CFile::fs_SetOwnerRecursive(Tree, Administrators, true);
				DMibExpect(CFile::fs_GetOwner(Directory), ==, Administrators);
				DMibExpect(fg_GetAcl(Directory / "File").f_Find(";;;LS)"), <, 0);

				{
					DMibTestPath("As the root");
					CFile::fs_SetOwnerRecursive(Tree / "A", LocalService, true);
					DMibExpect(CFile::fs_GetOwner(Directory), ==, LocalService);
				}
			}
			{
				DMibTestPath("Recursive below a directory whose permissions can't be read");
				CStr Tree = Root / "Intermediate";
				CStr Directory = Tree / "Directory";
				CStr File = Directory / "File";
				CFile::fs_CreateDirectory(Directory);
				CFile::fs_WriteStringToFile(File, "Test");
				CFile::fs_SetOwner(File, LocalService);
				fg_SetAcl(File, "D:(A;;FA;;;BA)(A;;FR;;;LS)", true);
				CFile::fs_SetOwner(Directory, LocalService);
				fg_SetAcl(Tree, "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;0x1200a9;;;WD)");
				// Administrators can list this directory without READ_CONTROL. Its children can still inherit changes from the root.
				fg_SetAcl(Directory, "D:(A;;0x1000a9;;;BA)", true);
				if (!fg_HasBackupPrivilege())
					DMibExpect(CFile::fs_GetAttributes(Directory) & EFileAttrib_AllUnixPermissions, ==, EFileAttrib_None);
				uint32 Mode = fg_GetMode(File);
				DMibExpect(Mode & 0007, ==, 0);

				CFile::fs_SetOwnerRecursive(Tree, LocalService);
				DMibExpect(CFile::fs_GetOwner(Directory), ==, LocalService);
				DMibExpect(fg_GetMode(File), ==, Mode);
			}
			for (CStr const &OldGroup : {CStr("S-1-5-18"), CStr("S-1-5-32-544"), CStr("S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464"), CStr("S-1-5-19")})
			{
				DMibTestPath("A new group doesn't get what {} had"_f << OldGroup);
				// S-1-5-19 makes Local Service both owner and group.
				CStr Tree = Root / "OldGroup";
				CStr File = Tree / "File";
				CStr Child = Tree / "Directory" / "Child";
				CStr Users = fg_GetName("S-1-5-32-545");
				CStr Acl = "D:(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464)(A;;FA;;;LS)(A;;0x1200a9;;;BU)";
				CFile::fs_CreateDirectory(CFile::fs_GetPath(Child));
				for (CStr const &Path : {File, Child})
				{
					CFile::fs_WriteStringToFile(Path, "Test");
					CFile::fs_SetGroup(Path, OldGroup);
					CFile::fs_SetOwner(Path, LocalService);
				}
				for (CStr const &Path : {Tree, CFile::fs_GetPath(Child)})
				{
					CFile::fs_SetGroup(Path, OldGroup);
					CFile::fs_SetOwner(Path, LocalService);
					fg_SetAcl(Path, Acl, true);
				}
				for (CStr const &Path : {File, Child})
				{
					fg_SetAcl(Path, Acl, true);
					DMibTestPath(CFile::fs_GetFile(Path));
					DMibExpect(fg_GetMode(Path), ==, 0755);
				}
				CFile::fs_SetGroup(File, Users);
				DMibExpect(CFile::fs_GetGroup(File), ==, Users);
				DMibExpect(fg_GetMode(File), ==, 0755);
				DMibExpect(fg_GetAcl(File).f_Find("(A;;0x1200a9;;;BU)"), >=, 0);

				CFile::fs_SetGroupRecursive(Tree, Users);
				DMibExpect(CFile::fs_GetGroup(Child), ==, Users);
				DMibExpect(fg_GetMode(Child), ==, 0755);
				DMibExpect(fg_GetAcl(Child).f_Find("(A;;0x1200a9;;;BU)"), >=, 0);
				CFile::fs_DeleteDirectoryRecursive(Tree, true);
			}
			{
				DMibTestPath("Guests get no read data right through a directory for Users");
				CStr Directory = Root / "ForUsers";
				CStr File = Directory / "File";
				CStr Guests = fg_GetName("S-1-5-32-546");
				CFile::fs_CreateDirectory(Directory);
				fg_SetAcl(Directory, "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1200a9;;;BU)");
				CFile::fs_WriteStringToFile(File, "Test");
				CFile::fs_SetGroup(File, Guests);
				fg_SetMode(File, 0640);
				DMibExpect(fg_GetMode(File), ==, 0640);
				DMibExpect(fg_GetAcl(File).f_Find("(A;;0x1200a9;;;BG)"), <, 0);
				DMibExpect(fg_GetAcl(File).f_Find("(A;;FR;;;BG)"), <, 0);
			}
			{
				DMibTestPath("Recursive ownership removes the previous directory owner's entry from the link DACL");
				CStr Tree = Root / "LinkInTree";
				CStr Link = Tree / "Link";
				CFile::fs_CreateDirectory(Tree);
				fg_SetMode(Tree, 0700);
				CFile::fs_SetOwner(Tree, LocalService);
				CFile::fs_CreateSymbolicLink(Root / "Target", Link, EFileAttrib_File, ESymbolicLinkFlag_None);
				CFile::fs_SetOwnerOnLink(Link, Administrators);
				fg_SetModeOnLink(Link, 0644);
				DMibExpect(fg_AclOnLink(Link).f_Find(";;;LS)"), >=, 0);

				CFile::fs_SetOwnerRecursive(Tree, Administrators);
				DMibExpect(fg_AclOnLink(Link).f_Find(";;;LS)"), <, 0);
				DMibExpect(fg_GetModeOnLink(Link), ==, 0644);
			}
			{
				DMibTestPath("Recursive");
				CStr Tree = Root / "Tree";
				CFile::fs_CreateDirectory(Tree / "Inner");
				fg_SetMode(Tree, 0750);
				fg_Write(Tree / "Inner/File", 0600);
				CFile::fs_CreateSymbolicLink(Root / "Target", Tree / "Inner/Link", EFileAttrib_File, ESymbolicLinkFlag_None);
				fg_SetModeOnLink(Tree / "Inner/Link", 0711);
				DMibExpectTrue(CFile::fs_SetOwnerAndGroupRecursive(Tree, LocalService, Users));
				DMibExpect(CFile::fs_GetOwnerOnLink(Tree / "Inner/Link"), ==, LocalService);
				DMibExpect(fg_GetModeOnLink(Tree / "Inner/Link"), ==, 0711);
				DMibExpectFalse(CFile::fs_SetOwnerAndGroupRecursive(Tree, LocalService, Users));
				DMibExpect(CFile::fs_GetOwner(Tree / "Inner/File"), ==, LocalService);
				DMibExpect(CFile::fs_GetGroup(Tree / "Inner"), ==, Users);
				DMibExpect(fg_GetMode(Tree), ==, 0750);
				DMibExpect(fg_GetMode(Tree / "Inner"), ==, 0750);
				DMibExpect(fg_GetMode(Tree / "Inner/File"), ==, 0600);
			}
		};

		DMibTestSuite("Read mode 0640 from a DACL with OWNER RIGHTS and the Users group")
		{
			CStr File = fg_CreateRoot("ServerGroup") / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			CFile::fs_SetGroup(File, fg_GetName("S-1-5-32-545"));
			fg_SetAcl(File, "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFWSDWD;;;OW)(A;;FR;;;BU)");
			DMibExpect(fg_GetMode(File), ==, 0640);
		};

		DMibTestSuite("The owner chooses a group")
		{
			CStr File = fg_CreateRoot("Group") / "File";
			CFile::fs_WriteStringToFile(File, "Test");
			fg_TakeOwnership(File);
			fg_SetAcl(File, "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)");
			fg_SetMode(File, 0640);
			CFile::fs_SetGroup(File, fg_GetName("S-1-5-32-545"));
			DMibExpect(CFile::fs_GetGroup(File), ==, fg_GetName("S-1-5-32-545"));
			DMibExpect(fg_GetMode(File), ==, 0640);

			{
				DMibTestPath("Explicit DACL without WRITE_OWNER for Authenticated Users");
				CStr Inherits = CFile::fs_GetPath(File) / "Inherits";
				CFile::fs_WriteStringToFile(Inherits, "Test");
				fg_TakeOwnership(Inherits);
				fg_SetAcl(Inherits, "D:(A;;FA;;;SY)(A;;0x1301bf;;;AU)");
				CFile::fs_SetGroup(Inherits, fg_GetName("S-1-5-32-545"));
				DMibExpect(CFile::fs_GetGroup(Inherits), ==, fg_GetName("S-1-5-32-545"));
			}
			if (IsUserAnAdmin())
			{
				DMibTestPath("A group change that would revoke WRITE_DAC");
				CStr Shared = CFile::fs_GetPath(File) / "Shared";
				CFile::fs_WriteStringToFile(Shared, "Test");
				CFile::fs_SetOwner(Shared, fg_GetName("S-1-5-32-544"));
				fg_SetAcl(Shared, "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;AU)");
				CStr Acl = fg_GetAcl(Shared);
				CStr Error;
				fg_RunNotElevated
					(
						[&]
						{
							Error = fg_GetError
								(
									[&]
									{
										CFile::fs_SetGroup(Shared, fg_GetName("S-1-5-32-545"));
									}
								)
							;
						}
					)
				;
				DMibExpect(Error, !=, "");
				DMibExpect(fg_GetAcl(Shared), ==, Acl);

				CFile::fs_SetGroup(Shared, fg_GetName("S-1-5-32-545"));
				DMibExpect(CFile::fs_GetGroup(Shared), ==, fg_GetName("S-1-5-32-545"));
			}
			if (IsUserAnAdmin())
			{
				DMibTestPath("Low integrity");
				CStr Labelled = CFile::fs_GetPath(File) / "Labelled";
				CFile::fs_WriteStringToFile(Labelled, "Test");
				fg_TakeOwnership(Labelled);
				fg_SetMode(Labelled, 0600);
				PSECURITY_DESCRIPTOR pDescriptor = nullptr;
				ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(ML;;NW;;;LW)", SDDL_REVISION_1, &pDescriptor, nullptr);
				bool bLabelled = SetFileSecurityW(NFile::NPlatform::fg_ConvertToWindowsPathLocal(Labelled), LABEL_SECURITY_INFORMATION, pDescriptor);
				LocalFree(pDescriptor);
				DMibExpectTrue(bLabelled);

				CStr Error;
				fg_RunNotElevated
					(
						[&]
						{
							Error = fg_GetError
								(
									[&]
									{
										fg_SetMode(Labelled, 0644);
									}
								)
							;
						}
						, true
					)
				;
				DMibExpect(Error, ==, "");
				DMibExpect(fg_GetMode(Labelled), ==, 0644);
			}
			{
				DMibTestPath("A directory that is open without read sharing");
				CStr Directory = CFile::fs_GetPath(File) / "Locked";
				CFile::fs_CreateDirectory(Directory);
				fg_TakeOwnership(Directory);
				fg_SetAcl(Directory, "D:(A;OICI;FA;;;SY)(A;OICI;0x1301bf;;;AU)");
				fg_SetMode(Directory, 0700);
				CFile Lock;
				Lock.f_Open(Directory, EFileOpen_Write | EFileOpen_Directory);

				fg_SetMode(Directory, 0750);
				DMibExpect(fg_GetMode(Directory), ==, 0750);
				CFile::fs_SetGroup(Directory, fg_GetName("S-1-5-32-545"));
				DMibExpect(CFile::fs_GetGroup(Directory), ==, fg_GetName("S-1-5-32-545"));
			}
			{
				DMibTestPath("The child DACL gains an entry for the directory's new group");
				CStr Directory = CFile::fs_GetPath(File) / "Directory";
				CStr Child = Directory / "Child";
				CFile::fs_CreateDirectory(Directory);
				fg_TakeOwnership(Directory);
				fg_SetAcl(Directory, "D:(A;OICI;FA;;;SY)(A;OICI;0x1301bf;;;AU)");
				CFile::fs_WriteStringToFile(Child, "Test");
				DMibExpect(fg_GetAcl(Child).f_Find(";;;BU)"), <, 0);

				CFile::fs_SetGroup(Directory, fg_GetName("S-1-5-32-545"));
				DMibExpect(fg_GetAcl(Directory).f_Find(";;;BU)"), >=, 0);
				DMibTest(DMibExpr(fg_GetAcl(Child).f_Find(";;;BU)")) >= DMibExpr(aint(0)));
			}

			auto fSetOwner = [&]
				{
					CFile::fs_SetOwner(File, fg_GetName("S-1-5-19"));
				}
			;
			if (!IsUserAnAdmin())
			{
				DMibTestPath("Not elevated");
				CStr Owner = CFile::fs_GetOwner(File);
				DMibExpect(fg_GetError(fSetOwner), !=, "");
				DMibExpect(CFile::fs_GetOwner(File), ==, Owner);
			}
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

			CFile::fs_SetOwner(File, "MalterlibNoSuchAccount");
			DMibExpect(CFile::fs_GetOwner(File), ==, "");
			DMibExpect(CFile::fs_GetGroup(File), ==, "");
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
