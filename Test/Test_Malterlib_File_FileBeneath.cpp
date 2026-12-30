// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Test/Exception>
#include <Mib/File/File>
#include <Mib/File/FileBeneath>
#include <Mib/Thread/Thread>

#ifdef DPlatformFamily_Windows
#	include <Mib/Core/PlatformSpecific/WindowsError>
#	include <Windows.h>
#else
#	include <Mib/Core/PlatformSpecific/PosixErrNo>
#	include <Mib/Core/PlatformSpecific/PosixUser>
#	include <fcntl.h>
#	include <sys/stat.h>
#	include <unistd.h>
#endif

using namespace NMib;
using namespace NMib::NStr;
using namespace NMib::NContainer;
using namespace NMib::NFile;

namespace
{
	struct CFileBeneath_Tests : public NMib::NTest::CTest
	{
		void f_DoTests();
	};

	void CFileBeneath_Tests::f_DoTests()
	{
		DMibTestSuite("FileBeneath")
		{
			if (!CFile::fs_CanCreateSymbolicLink(EFileAttrib_File, ESymbolicLinkFlag_None))
			{
				DMibConOut("Skipped: the user cannot create symbolic links\n");
				return;
			}

			// What opening a link as a directory without following it fails with
#ifdef DPlatformFamily_Windows
			uint32 ProcessID = GetCurrentProcessId();
			CStr NotFollowedError = NMib::NPlatform::fg_Win32_GetLastErrorStr(ERROR_REPARSE_POINT_ENCOUNTERED);
			CStr RootNotFollowedError = NMib::NPlatform::fg_Win32_GetLastErrorStr(ERROR_DIRECTORY);
#else
			uint32 ProcessID = ::getpid();
			CStr NotFollowedError = NMib::NPlatform::fg_ErrnoString<CStr>(ENOTDIR);
			CStr RootNotFollowedError = NotFollowedError;
#endif

			static umint s_iTest = 0;
			CStr Base = CFile::fs_GetTemporaryDirectory() / CStr("MalterlibFileBeneathTest-{}-{}"_f << ProcessID << s_iTest++);
			CStr Root = Base / "Root";
			CStr Outside = Base / "Outside";
			CFile::fs_CreateDirectory(Root);
			CFile::fs_CreateDirectory(Outside);
			CFile::fs_WriteStringToFile(Outside / "Secret.txt", "secret", false);

			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_DeleteDirectoryRecursive(Base);
				}
			;

			auto fCreateFileLink = [](CStr const &_Target, CStr const &_Link)
				{
					CFile::fs_CreateSymbolicLink(_Target, _Link, EFileAttrib_File, ESymbolicLinkFlag_None);
				}
			;
			auto fCreateDirectoryLink = [](CStr const &_Target, CStr const &_Link)
				{
					CFile::fs_CreateSymbolicLink(_Target, _Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);
				}
			;

			DMibTestCategory("ReadWrite")
			{
				CFileBeneath::fs_WriteStringToFile(Root, "A/B/File.txt", "Hello");
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "A/B/File.txt", 100), ==, "Hello");
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "A/B/File.txt") == EFileBeneathType::mc_File);
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "A/B") == EFileBeneathType::mc_Directory);
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "A/Missing") == EFileBeneathType::mc_None);
				DMibExpectException
					(
						CFileBeneath::fs_ReadStringFromFile(Root, "A/B/File.txt", 2)
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'{}' is 5 bytes, more than the 2 allowed"_f << (Root / "A/B/File.txt"))
					)
				;

				auto Entries = CFileBeneath::fs_ListDirectory(Root, "A/B");
				DMibAssert(Entries.f_GetLen(), ==, 1);
				DMibExpect(Entries[0].m_Name, ==, "File.txt");
			};

			DMibTestCategory("Links")
			{
				CFile::fs_CreateDirectory(Root / "Links");
				fCreateFileLink(Outside / "Secret.txt", Root / "Links/ToSecret");
				fCreateDirectoryLink(Outside, Root / "Links/ToOutside");

				DMibExpectException
					(
						CFileBeneath::fs_ReadFile(Root, "Links/ToSecret", 100)
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'{}' isn't a regular file"_f << (Root / "Links/ToSecret"))
					)
				;
				DMibExpectException
					(
						CFileBeneath::fs_ReadFile(Root, "Links/ToOutside/Secret.txt", 100)
						, DMibImpErrorInstance
						(
							NMib::NFile::CExceptionFile
							, "Failed to open the directory 'Links/ToOutside' under '{}' without following links: {}"_f << Root << NotFollowedError
						)
					)
				;
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Links/ToSecret") == EFileBeneathType::mc_Other);

				// Writing through a planted link replaces the link and leaves its target alone
				CFileBeneath::fs_WriteStringToFile(Root, "Links/ToSecret", "replaced");
				DMibExpect(CFile::fs_ReadStringFromFile(Outside / "Secret.txt", true), ==, "secret");
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Links/ToSecret") == EFileBeneathType::mc_File);

				DMibExpectException
					(
						CFileBeneath::fs_WriteStringToFile(Root, "Links/ToOutside/New.txt", "x")
						, DMibImpErrorInstance
						(
							NMib::NFile::CExceptionFile
							, "Failed to open the directory 'Links/ToOutside' under '{}' without following links: {}"_f << Root << NotFollowedError
						)
					)
				;
				DMibExpectFalse(CFile::fs_FileExists(Outside / "New.txt"));

				{
					DMibTestPath("DirectoryLinks");

					// The same for a link to a directory
					fCreateDirectoryLink(Outside, Root / "Links/Directory");
					CFileBeneath::fs_WriteStringToFile(Root, "Links/Directory", "replaced");
					DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "Links/Directory", 100), ==, "replaced");
					DMibExpectTrue(CFile::fs_FileExists(Outside / "Secret.txt"));

					// Neither creating a directory nor renaming goes through a link
					DMibExpectException
						(
							CFileBeneath::fs_CreateDirectory(Root, "Links/ToOutside/New")
							, DMibImpErrorInstance
							(
								NMib::NFile::CExceptionFile
								, "Failed to open the directory 'Links/ToOutside' under '{}' without following links: {}"_f << Root << NotFollowedError
							)
						)
					;
					DMibExpectException
						(
							CFileBeneath::fs_CreateDirectory(Root, "Links/ToOutside")
							, DMibImpErrorInstance
							(
								NMib::NFile::CExceptionFile
								, "Failed to open the directory 'Links/ToOutside' under '{}' without following links: {}"_f << Root << NotFollowedError
							)
						)
					;
					DMibExpectTrue(CFileBeneath::fs_Rename(Root, "Links/ToOutside", "Links/Moved", true));
					DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Links/Moved") == EFileBeneathType::mc_Other);

					auto Entries = CFileBeneath::fs_ListDirectory(Root, "Links");
					DMibAssert(Entries.f_GetLen(), ==, 3);
					for (auto &Entry : Entries)
					{
						DMibTestPath(Entry.m_Name);
						DMibExpectTrue(Entry.m_Type == (Entry.m_Name == "Moved" ? EFileBeneathType::mc_Other : EFileBeneathType::mc_File));
					}
				}

				// Deleting a tree deletes links inside it as links
				CFileBeneath::fs_DeleteRecursive(Root, "Links");
				DMibExpectTrue(CFile::fs_FileExists(Outside / "Secret.txt"));
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Links") == EFileBeneathType::mc_None);
			};

			DMibTestCategory("AbortDelete")
			{
				for (CStr Directory : {"Abort/A", "Abort/B"})
				{
					for (umint iFile = 0; iFile < 5; ++iFile)
						CFileBeneath::fs_WriteStringToFile(Root, Directory / CStr("File{}.txt"_f << iFile), "x");
				}
				CFileBeneath::fs_WriteStringToFile(Root, "Abort/File.txt", "x");

				auto fCountFiles = [&]
					{
						return CFile::fs_FindFiles(Root / "Abort/*", EFileAttrib_File, true).f_GetLen();
					}
				;

				DMibAssert(fCountFiles(), ==, 11);

				umint nChecks = 0;
				umint nAbortAtCheck = 0;
				auto fDelete = [&]
					{
						nChecks = 0;
						CFileBeneath::fs_DeleteRecursive
							(
								Root
								, "Abort"
								, [&]
								{
									if (++nChecks == nAbortAtCheck)
										DMibError("Aborted by the test");
								}
							)
						;
					}
				;

				// The first check visits "Abort". The third throws while listing the second child, before any deletion.
				{
					DMibTestPath("Listing");
					nAbortAtCheck = 3;
					DMibExpectException(fDelete(), DMibErrorInstance("Aborted by the test"));
					DMibExpect(nChecks, ==, 3);
					DMibExpect(fCountFiles(), ==, 11);
				}

				// The 14 entries, 13 child names and 3 directory removals account for 30 checks. The last precedes removal of "Abort".
				{
					DMibTestPath("DirectoryRemoval");
					nAbortAtCheck = 30;
					DMibExpectException(fDelete(), DMibErrorInstance("Aborted by the test"));
					DMibExpect(nChecks, ==, 30);
					DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Abort") == EFileBeneathType::mc_Directory);
					DMibExpectTrue(CFile::fs_FindFiles(Root / "Abort/*", EFileAttrib_File | EFileAttrib_Directory, true).f_IsEmpty());
				}

				nAbortAtCheck = 0;
				fDelete();
				DMibExpect(nChecks, ==, 2);
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Abort") == EFileBeneathType::mc_None);
			};

			DMibTestCategory("LongName")
			{
				// The temporary file of a write isn't named after the target, so a name as long as a name can be is writable
				CStr Name;
				for (umint iCharacter = 0; iCharacter < 255; ++iCharacter)
					Name += "n";
				CFileBeneath::fs_WriteStringToFile(Root, Name, "long");
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, Name, 100), ==, "long");
			};

			DMibTestCategory("ConcurrentWrites")
			{
				// Writes of one target from several threads each use a temporary file of their own
				NAtomic::TCAtomic<umint> nFailed = 0;
				TCVector<NStorage::TCUniquePointer<NThread::CThreadObject>> Threads;
				for (umint iThread = 0; iThread < 8; ++iThread)
				{
					Threads.f_Insert
						(
							NThread::CThreadObject::fs_StartThread
							(
								[&, iThread](NThread::CThreadObject *_pThread) -> aint
								{
									for (umint iWrite = 0; iWrite < 50; ++iWrite)
									{
										try
										{
											CFileBeneath::fs_WriteStringToFile(Root, "Concurrent.txt", "{}"_f << iThread);
										}
										catch (NException::CException const &)
										{
											nFailed.f_FetchAdd(1);
										}
									}

									return 0;
								}
								, "FileBeneath write"
							)
						)
					;
				}

				Threads.f_Clear();

				DMibExpect(nFailed.f_Load(), ==, 0);
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "Concurrent.txt", 100).f_GetLen(), ==, 1);
				TCVector<CStr> Temporary;
				for (auto &File : CFile::fs_FindFiles(Root / "*", EFileAttrib_File))
				{
					if (CFile::fs_GetFile(File).f_Find(".tmp") >= 0)
						Temporary.f_Insert(File);
				}

				DMibExpect(Temporary, ==, TCVector<CStr>{});
			};

			DMibTestCategory("ConcurrentLink")
			{
				// Another process that swaps a directory for a link can make operations fail, but never makes them reach the target
				CFile::fs_CreateDirectory(Base / "SwapOutside");
				CFile::fs_WriteStringToFile(Base / "SwapOutside/File.txt", "outside", false);

				NAtomic::TCAtomic<bool> bStop = false;
				auto pThread = NThread::CThreadObject::fs_StartThread
					(
						[&](NThread::CThreadObject *_pThread) -> aint
						{
							while (!bStop.f_Load())
							{
								try
								{
									CFileBeneath::fs_DeleteRecursive(Root, "Swap");
									fCreateDirectoryLink(Base / "SwapOutside", Root / "Swap");
									CFileBeneath::fs_DeleteRecursive(Root, "Swap");
									CFileBeneath::fs_CreateDirectory(Root, "Swap");
								}
								catch (NException::CException const &)
								{
									// The other thread can have created the directory or have a file in it
								}
							}

							return 0;
						}
						, "FileBeneath swap"
					)
				;

				umint nReadOutside = 0;
				umint nSucceeded = 0;
				for (umint iAttempt = 0; iAttempt < 1000; ++iAttempt)
				{
					auto fTry = [&](auto &&_fOperation)
						{
							try
							{
								_fOperation();
								++nSucceeded;
							}
							catch (NException::CException const &)
							{
								// Expected while the directory is a link or missing
							}
						}
					;

					fTry
						(
							[&]
							{
								CFileBeneath::fs_WriteStringToFile(Root, "Swap/File.txt", "inside");
							}
						)
					;
					fTry
						(
							[&]
							{
								nReadOutside += CFileBeneath::fs_ReadStringFromFile(Root, "Swap/File.txt", 100) != "inside";
							}
						)
					;
					fTry
						(
							[&]
							{
								CFileBeneath::fs_DeleteRecursive(Root, "Swap/File.txt");
							}
						)
					;
				}

				bStop.f_Store(true);
				pThread.f_Clear();

				DMibExpect(nReadOutside, ==, 0);
				DMibExpect(nSucceeded, >, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(Base / "SwapOutside/File.txt", true), ==, "outside");
				DMibExpect(CFile::fs_FindFiles(Base / "SwapOutside/*", EFileAttrib_File).f_GetLen(), ==, 1);
			};

			DMibTestCategory("RootLink")
			{
				// A root that is a link isn't followed, also when it is given with a trailing slash or ending in "."
				CStr LinkRoot = Base / "LinkRoot";
				fCreateDirectoryLink(Outside, LinkRoot);

				for (CStr Given : {LinkRoot, CStr(LinkRoot + "/"), CStr(LinkRoot + "//")})
				{
					DMibTestPath(Given);
					DMibExpectException
						(
							CFileBeneath::fs_ReadFile(Given, "Secret.txt", 100)
							, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "Failed to open the directory '{}': {}"_f << Given << RootNotFollowedError)
						)
					;
				}

				for (CStr Given : {CStr(LinkRoot + "/."), CStr(Root + "/..")})
				{
					DMibTestPath(Given);
					DMibExpectException
						(
							CFileBeneath::fs_ReadFile(Given, "Secret.txt", 100)
							, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "The directory '{}' doesn't end in a name, so it can't be opened without following links"_f << Given)
						)
					;
				}

				// The root itself is checked like any other path: a link there isn't a directory
				DMibExpectException
					(
						CFileBeneath::fs_GetType(LinkRoot, ".")
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "Failed to open the directory '{}': {}"_f << LinkRoot << RootNotFollowedError)
					)
				;
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, ".") == EFileBeneathType::mc_Directory);

				CFileBeneath::fs_WriteStringToFile(Root + "/", "TrailingSlash.txt", "x");
				DMibExpect(CFile::fs_ReadStringFromFile(Root / "TrailingSlash.txt", true), ==, "x");
			};

			DMibTestCategory("Permissions")
			{
				// A directory that can't be opened hides what is in it, so checking past it fails instead of finding nothing
				CFileBeneath::fs_WriteStringToFile(Root, "Hidden/Inner/config", "x");
				fCreateDirectoryLink(Outside, Root / "ToOutside");
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "ToOutside/Secret.txt") == EFileBeneathType::mc_None);
				DMibExpectException
					(
						CFileBeneath::fs_ReadFile(Root / "ToOutside", "Secret.txt", 100)
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "Failed to open the directory '{}': {}"_f << (Root / "ToOutside") << RootNotFollowedError)
					)
				;
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Hidden/Inner/config/Below") == EFileBeneathType::mc_None);

#ifndef DPlatformFamily_Windows
				auto RestoreModes = g_OnScopeExit / [&]
					{
						::chmod((Root / "Hidden").f_GetStr(), 0755);
					}
				;

				if (::geteuid() != 0)
				{
					DMibAssert(::chmod((Root / "Hidden").f_GetStr(), 0), ==, 0);
					auto HiddenError = DMibImpErrorInstance
						(
							NMib::NFile::CExceptionFile
							, "Failed to open the directory 'Hidden' under '{}' without following links: {}"_f << Root << NMib::NPlatform::fg_ErrnoString<CStr>(EACCES)
						)
					;
					DMibExpectException(CFileBeneath::fs_GetType(Root, "Hidden/Inner"), HiddenError);
					DMibExpectException(CFileBeneath::fs_GetType(Root, "Hidden/Inner/config"), HiddenError);

					// Listable but without search permission: its entries can't be checked
					DMibAssert(::chmod((Root / "Hidden").f_GetStr(), 0400), ==, 0);
					auto Entries = CFileBeneath::fs_ListDirectory(Root, "Hidden");
					DMibAssert(Entries.f_GetLen(), ==, 1);
					DMibExpectTrue(Entries[0].m_Type == EFileBeneathType::mc_Other);
				}
#endif
			};

#ifdef DPlatformFamily_Windows
			DMibTestCategory("OpenAndReadOnly")
			{
				// Files that others have open, or that are read-only, can be replaced and deleted as on other platforms
				CFileBeneath::fs_WriteStringToFile(Root, "InUse/File.txt", "1");
				CFile::fs_SetAttributes(Root / "InUse/File.txt", EFileAttrib_ReadOnly);
				CFile File;
				File.f_Open(Root / "InUse/File.txt", EFileOpen_Read | EFileOpen_ShareAll);

				CFileBeneath::fs_WriteStringToFile(Root, "InUse/File.txt", "2");
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "InUse/File.txt", 100), ==, "2");

				CFile Replaced;
				Replaced.f_Open(Root / "InUse/File.txt", EFileOpen_Read | EFileOpen_ShareAll);
				CFileBeneath::fs_DeleteRecursive(Root, "InUse");
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "InUse") == EFileBeneathType::mc_None);
			};

			DMibTestCategory("VolumeName")
			{
				// A volume without a drive letter can only be named by itself
				CFileBeneath::fs_WriteStringToFile(Root, "Volume/File.txt", "1");
				ch16 VolumeName[64] = {};
				DMibAssertTrue(GetVolumeNameForVolumeMountPointW(CWStr(Root.f_Left(2) + "\\"), VolumeName, 64) != 0);

				CStr Volume = CStr(CWStr(VolumeName)).f_ReplaceChar('\\', '/').f_Replace("//?/", "//./").f_TrimRight("/");
				CStr Below = Root.f_Extract(3) / "Volume";
				for (CStr Given : {Volume, CStr(Volume + "/")})
				{
					DMibTestPath(Given);
					DMibExpect(CFileBeneath::fs_ReadStringFromFile(Given, Below / "File.txt", 100), ==, "1");
					DMibExpectTrue(CFileBeneath::fs_GetType(Given, "") == EFileBeneathType::mc_Directory);
					CFileBeneath::fs_SetOwnerAndGroup(Given, Below, "", CFile::fs_GetGroup(Root / "Volume"));
				}
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Volume / Below, "File.txt", 100), ==, "1");
				CFileBeneath::fs_SetOwnerAndGroup(Volume / Below, "", "", CFile::fs_GetGroup(Root / "Volume"));
			};

			DMibTestCategory("Streams")
			{
				CFileBeneath::fs_WriteStringToFile(Root, "Streams.txt", "1");
				DMibExpectExceptionType(CFileBeneath::fs_GetType(Root, "Streams.txt:Stream"), NMib::NFile::CExceptionFile);
				DMibExpectExceptionType(CFileBeneath::fs_SetOwnerAndGroup(Root, "Streams.txt::$DATA", "", CFile::fs_GetGroup(Root)), NMib::NFile::CExceptionFile);
			};

			DMibTestCategory("LongPath")
			{
				CStr Directory = "Long";
				for (umint iDirectory = 0; iDirectory < 4; ++iDirectory)
					Directory = Directory / CStr("{}nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn"_f << iDirectory);
				CFileBeneath::fs_WriteStringToFile(Root, Directory / "File.txt", "1");
				CFileBeneath::fs_SetOwnerAndGroup(Root, Directory / "File.txt", "", CFile::fs_GetGroup(Root));

				ch16 VolumeName[64] = {};
				DMibAssertTrue(GetVolumeNameForVolumeMountPointW(CWStr(Root.f_Left(2) + "\\"), VolumeName, 64) != 0);
				CStr Volume = CStr(CWStr(VolumeName)).f_ReplaceChar('\\', '/').f_Replace("//?/", "//./").f_TrimRight("/");
				CFileBeneath::fs_SetOwnerAndGroup(Volume, Root.f_Extract(3) / Directory / "File.txt", "", CFile::fs_GetGroup(Root));
				CFileBeneath::fs_DeleteRecursive(Root, "Long");
			};

			DMibTestCategory("ManyEntries")
			{
				// More than fits in one listing
				CFileBeneath::fs_CreateDirectory(Root, "Many");
				CStr Suffix;
				for (umint iCharacter = 0; iCharacter < 200; ++iCharacter)
					Suffix += "n";
				for (umint iFile = 0; iFile < 400; ++iFile)
					CFileBeneath::fs_WriteStringToFile(Root, "Many/{}{}"_f << iFile << Suffix, "");
				TCSet<CStr> Names;
				for (auto &Entry : CFileBeneath::fs_ListDirectory(Root, "Many"))
					Names[Entry.m_Name];
				DMibExpect(Names.f_GetLen(), ==, 400);
				CFileBeneath::fs_DeleteRecursive(Root, "Many");
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Many") == EFileBeneathType::mc_None);
			};
#else
			DMibTestCategory("Fifo")
			{
				DMibAssert(::mkfifo((Root / "Fifo").f_GetStr(), 0644), ==, 0);
				DMibExpectException(CFileBeneath::fs_ReadFile(Root, "Fifo", 100), DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'{}' isn't a regular file"_f << (Root / "Fifo")));
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Fifo") == EFileBeneathType::mc_Other);
			};
#endif

			DMibTestCategory("Paths")
			{
				DMibExpectException
					(
						CFileBeneath::fs_ReadFile(Root, "../Outside/Secret.txt", 100)
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'../Outside/Secret.txt' has a component that could leave its root")
					)
				;
				DMibExpectException
					(
						CFileBeneath::fs_ReadFile(Root, "/etc/passwd", 100)
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'/etc/passwd' is an absolute path, not one relative to a root")
					)
				;
				DMibExpect(CFileBeneath::fs_SplitRelativePath("./A//B/"), ==, (TCVector<CStr>{"A", "B"}));
				DMibExpect(CFileBeneath::fs_SplitRelativePath("."), ==, TCVector<CStr>{});

				// Malterlib checks out on Windows too, so a name Windows can't hold is refused
				DMibExpectException
					(
						CFileBeneath::fs_SplitRelativePath("A/aux.txt")
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'A/aux.txt' isn't a safe relative path: it can't contain AUX alone or with dots on both or either sides")
					)
				;
				DMibExpectException
					(
						CFileBeneath::fs_SplitRelativePath("A/b:c")
						, DMibImpErrorInstance(NMib::NFile::CExceptionFile, "'A/b:c' isn't a safe relative path: it can't the character :")
					)
				;
			};

			DMibTestCategory("Owner")
			{
				CFileBeneath::fs_WriteStringToFile(Root, "Owned/Dir/File.txt", "x");
				// The setter looks up names, so the directory's owner and group must have entries in the account database.
				CStr Owner = CFile::fs_GetOwner(Root / "Owned/Dir");
				CStr Group = CFile::fs_GetGroup(Root / "Owned/Dir");

				CFileBeneath::fs_SetOwnerAndGroup(Root, "Owned/Dir", Owner, Group);
				CFileBeneath::fs_SetOwnerAndGroup(Root, "", Owner, Group);
				CFileBeneath::fs_SetOwnerAndGroup(Root, "Owned/Dir/File.txt", "", Group);

				// Checking and changing owners also takes names that fs_SplitRelativePath refuses to create
				CFile::fs_WriteStringToFile(Root / "Owned/paper.aux", "x", false);
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "Owned/paper.aux") == EFileBeneathType::mc_File);
				CFileBeneath::fs_SetOwnerAndGroup(Root, "Owned/paper.aux", "", Group);
				DMibExpectExceptionType(CFileBeneath::fs_GetType(Root, "../Outside"), NMib::NFile::CExceptionFile);
				DMibExpectExceptionType(CFileBeneath::fs_SetOwnerAndGroup(Root, "../Outside", "", Group), NMib::NFile::CExceptionFile);

#ifndef DPlatformFamily_Windows
				// Without O_SEARCH support, opening the directory for reading can fail with the read mode bits cleared.
				// Run these cases as root on that macOS configuration.
				bool bSearchOnlyOpens = true;
#	ifdef DPlatformFamily_macOS
				bSearchOnlyOpens = ::geteuid() == 0;
#		ifdef O_SEARCH
				if (__builtin_available(macOS 13, *))
					bSearchOnlyOpens = true;
#		endif
#	endif

				if (bSearchOnlyOpens)
				{
					{
						DMibTestPath("Search only");

						DMibAssert(::chmod((Root / "Owned").f_GetStr(), 0300), ==, 0);
						auto RestoreMode = g_OnScopeExit / [&]
							{
								::chmod((Root / "Owned").f_GetStr(), 0755);
							}
						;

						CFileBeneath::fs_SetOwnerAndGroup(Root, "Owned/Dir/File.txt", "", Group);
					}

					{
						DMibTestPath("Search only root");

						DMibAssert(::chmod((Root / "Owned/Dir").f_GetStr(), 0300), ==, 0);
						auto RestoreMode = g_OnScopeExit / [&]
							{
								::chmod((Root / "Owned/Dir").f_GetStr(), 0755);
							}
						;

						CFileBeneath::fs_SetOwnerAndGroup(Root / "Owned/Dir", "", "", Group);
						CFileBeneath::fs_SetOwnerAndGroup(Root / "Owned/Dir", ".", "", Group);
					}
				}
#endif

				CFile::fs_CreateDirectory(Root / "OwnerLinks");
				fCreateDirectoryLink(Outside, Root / "OwnerLinks/ToOutside");
				DMibExpectException
					(
						CFileBeneath::fs_SetOwnerAndGroup(Root, "OwnerLinks/ToOutside/Secret.txt", Owner, Group)
						, DMibImpErrorInstance
						(
							NMib::NFile::CExceptionFile
							, "Failed to open the directory 'OwnerLinks/ToOutside' under '{}' without following links: {}"_f << Root << NotFollowedError
						)
					)
				;

				// A dangling link makes accidental link following fail even when the test assigns the link its current group.
				fCreateFileLink(Root / "Missing", Root / "OwnerLinks/Dangling");
				CFileBeneath::fs_SetOwnerAndGroup(Root, "OwnerLinks/Dangling", "", CFile::fs_GetGroupOnLink(Root / "OwnerLinks/Dangling"));

#ifndef DPlatformFamily_Windows
				// Choose a group the caller belongs to so an unprivileged owner can assign it. The group must differ from the
				// target's group to make an accidental change to the target visible.
				struct stat OutsideStat;
				DMibAssert(::stat(Outside.f_GetStr(), &OutsideStat), ==, 0);

				gid_t Groups[256];
				int nGroups = ::getgroups(256, Groups);
				CStr OtherGroup;
				for (int iGroup = 0; iGroup < nGroups && OtherGroup.f_IsEmpty(); ++iGroup)
				{
					if (Groups[iGroup] == OutsideStat.st_gid)
						continue;

					NMib::NPlatform::CGetGrGidState State;
					if (group *pGroup = NMib::NPlatform::fg_Helper_GetGrGid(Groups[iGroup], State))
						OtherGroup = pGroup->gr_name;
				}

				if (!OtherGroup.f_IsEmpty())
				{
					CStr OutsideGroup = CFile::fs_GetGroup(Outside);
					CFileBeneath::fs_SetOwnerAndGroup(Root, "OwnerLinks/ToOutside", "", OtherGroup);
					DMibExpect(CFile::fs_GetGroup(Outside), ==, OutsideGroup);
					DMibExpect(CFile::fs_GetGroupOnLink(Root / "OwnerLinks/ToOutside"), ==, OtherGroup);
				}
#endif
			};

			DMibTestCategory("Rename")
			{
				CFileBeneath::fs_WriteStringToFile(Root, "From.txt", "1");
				CFileBeneath::fs_WriteStringToFile(Root, "Existing.txt", "2");
				DMibExpectFalse(CFileBeneath::fs_Rename(Root, "From.txt", "Existing.txt", true));
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "Existing.txt", 10), ==, "2");
				DMibExpectTrue(CFileBeneath::fs_Rename(Root, "From.txt", "Moved/To.txt", true));
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "Moved/To.txt", 10), ==, "1");

				// A directory doesn't replace a link, and a rename that fails keeps what is at its target
				CFileBeneath::fs_CreateDirectory(Root, "RenamedDirectory");
				fCreateDirectoryLink(Outside, Root / "RenameTarget");
				DMibExpectExceptionType(CFileBeneath::fs_Rename(Root, "RenamedDirectory", "RenameTarget", false), NMib::NFile::CExceptionFile);
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "RenamedDirectory") == EFileBeneathType::mc_Directory);
				DMibExpectTrue(CFileBeneath::fs_GetType(Root, "RenameTarget") == EFileBeneathType::mc_Other);

#ifdef DPlatformFamily_Windows
				// Windows can't rename a file that is open without sharing deletion
				CFileBeneath::fs_WriteStringToFile(Root, "Locked.txt", "3");
				{
					CFile Locked;
					Locked.f_Open(Root / "Locked.txt", EFileOpen_Read | EFileOpen_ShareRead);
					DMibExpectExceptionType(CFileBeneath::fs_Rename(Root, "Locked.txt", "RenameTarget", false), NMib::NFile::CExceptionFile);
				}
				DMibExpect(CFile::fs_ResolveSymbolicLink(Root / "RenameTarget"), ==, Outside);
#endif
				CFileBeneath::fs_Rename(Root, "Existing.txt", "RenameTarget", false);
				DMibExpect(CFileBeneath::fs_ReadStringFromFile(Root, "RenameTarget", 10), ==, "2");
				DMibExpectTrue(CFile::fs_FileExists(Outside / "Secret.txt"));
			};
		};
	}
}

DMibTestRegister(CFileBeneath_Tests, Malterlib::File);
