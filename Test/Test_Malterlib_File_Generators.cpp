// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/File/File>
#include <Mib/File/Generators>
#include <Mib/Test/Test>

namespace
{
	using namespace NMib;
	using namespace NMib::NConcurrency;
	using namespace NMib::NContainer;
	using namespace NMib::NFile;
	using namespace NMib::NStr;

	fp64 g_Timeout = 60.0 * NTest::gc_TimeoutMultiplier;

	struct CFileGenerators_Tests : public NTest::CTest
	{
		void f_DoTests();
	};

	void CFileGenerators_Tests::f_DoTests()
	{
		DMibTestSuite("ReadFileGenerator") -> TCFuture<void>
		{
			constexpr umint c_nChunkBytes = 2 * 1024 * 1024; // Large enough that reads still run when the generator is destroyed.
			constexpr umint c_nChunks = 20;

			CStr Directory = CFile::fs_GetProgramDirectory() / "FileGenerators";
			fg_TestAddCleanupPath(Directory);
			CStr Path = Directory / "Data";

			CByteVector Contents;
			Contents.f_SetLen(c_nChunkBytes * c_nChunks);
			for (umint iByte = 0; iByte < Contents.f_GetLen(); ++iByte)
				Contents[iByte] = uint8(iByte + iByte / c_nChunkBytes); // Differs between the chunks.

			{
				auto BlockingActorCheckout = fg_BlockingActor();
				co_await
					(
						g_Dispatch(BlockingActorCheckout) / [Directory, Path, Contents]
						{
							CFile::fs_CreateDirectory(Directory);
							CFile::fs_WriteFile(Contents, Path);
						}
					)
					.f_Timeout(g_Timeout, "Timed out writing the file")
				;
			}

			auto fGenerator = [&]
				{
					return fg_ReadFileGenerator(CReadFileGeneratorParams{.m_Path = Path, .m_ReadAhead = 16, .m_ChunkSize = c_nChunkBytes});
				}
			;

			{
				DMibTestPath("Read All");

				CByteVector Read;
				for (auto iData = co_await fGenerator().f_GetPipelinedIterator(); iData; co_await ++iData)
					Read.f_Insert((*iData).f_GetArray(), (*iData).f_GetLen());

				DMibExpectTrue(Read == Contents);
			}

			{
				DMibTestPath("Destroy While Reading");

				// The reads ahead still run when the generator is destroyed, and must not use the file after it was closed.
				umint nRead = 0;
				for (umint iDestroy = 0; iDestroy < 50; ++iDestroy)
				{
					auto iData = co_await fGenerator().f_GetPipelinedIterator();
					if (iData)
						++nRead;
					co_await fg_Move(iData).f_Destroy().f_Timeout(g_Timeout, "Timed out destroying the generator");
				}
				DMibExpect(nRead, ==, umint(50));
			}

			co_return {};
		};
	}

	DMibTestRegister(CFileGenerators_Tests, Malterlib::File);
}
