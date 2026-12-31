// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_File_Generators.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Concurrency/LogError>

namespace NMib::NFile
{
	NConcurrency::TCAsyncGenerator<NContainer::CIOByteVector> fg_ReadFileGenerator(CReadFileGeneratorParams _Params)
	{
		auto CaptureScope = co_await NConcurrency::g_CaptureExceptions;

		auto fReturnError = [&](NException::CExceptionPointer &&_pException) -> NException::CExceptionPointer
			{
				if (_Params.m_fOnError)
					_Params.m_fOnError(_pException).f_DiscardResult();

				return fg_Move(_pException);
			}
		;

		NStorage::TCSharedPointer<NFile::CFile> pFile;
		uint64 FileSize = 0;
		{
			auto BlockingActorCheckout = NConcurrency::fg_BlockingActor();
			auto FileResult = co_await
				(
					NConcurrency::g_Dispatch(BlockingActorCheckout) / [Path = _Params.m_Path, ParamFileSize = _Params.m_FileSize]() mutable
					{
						NStorage::TCSharedPointer<NFile::CFile> pFile = fg_Construct();
						pFile->f_Open(Path, NFile::EFileOpen_Read | NFile::EFileOpen_ShareAll | NFile::EFileOpen_NoLocalCache);
						uint64 FileSize = ParamFileSize != TCLimitsInt<uint64>::mc_Max ? ParamFileSize : pFile->f_GetLength();
						return fg_Tuple(fg_Move(pFile), FileSize);
					}
				)
				.f_Wrap()
			;

			if (!FileResult)
				co_return fReturnError(FileResult.f_GetException());

			auto [pFileResult, FileSizeResult] = fg_Move(*FileResult);

			pFile = fg_Move(pFileResult);
			FileSize = FileSizeResult;
		}

		NConcurrency::CRoundRobinBlockingActors BlockingActors(4);
		NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> pEnded = fg_Construct(false); // Reads that have not started when the generator ends are skipped.

		auto DestroyFile = co_await NConcurrency::fg_AsyncDestroyGeneric
			(
				[&]() -> NConcurrency::TCFuture<void>
				{
					auto pLocalFile = fg_Move(pFile);
					auto LocalBlockingActors = fg_Move(BlockingActors);
					pEnded->f_Store(true);

					// Reads ahead can still run when the generator is aborted. Each actor runs its calls in order, so wait for another call on all of them
					// before closing the file.
					NConcurrency::TCFutureVector<void> ReadsDone;
					for (auto &Checkout : LocalBlockingActors.m_Checkouts)
					{
						NConcurrency::g_Dispatch(Checkout) / []
							{
							}
							> ReadsDone
						;
					}
					co_await NConcurrency::fg_AllDone(ReadsDone).f_Wrap() > NConcurrency::fg_LogError("ReadFileGenerator", "Failed to wait for the reads of a file");

					LocalBlockingActors.m_iCheckout = 0; // Close the file on an actor that has read, if there is one.
					co_await
						(
							NConcurrency::g_Dispatch(*LocalBlockingActors) / [pLocalFile = fg_Move(pLocalFile)]() mutable
							{
								pLocalFile->f_Close();
							}
						)
					;

					co_return {};
				}
			)
		;

		umint ReadAhead = _Params.m_ReadAhead;
		NContainer::TCLinkedList<NConcurrency::TCFuture<NContainer::CIOByteVector>> ReadAheadFutures;

		auto ChunkSize = _Params.m_ChunkSize;

		uint64 Position = _Params.m_StartPosition;

		while (Position < FileSize)
		{
			umint ThisTime = fg_Min(FileSize - Position, ChunkSize);

			ReadAheadFutures.f_Insert
				(
					NConcurrency::g_Dispatch(*BlockingActors) / [pFile, pEnded, ThisTime, Position]() mutable
					{
						NContainer::CIOByteVector Buffer;
						if (pEnded->f_Load())
							return Buffer;

						Buffer.f_SetLen(ThisTime);

						pFile->f_ReadNoLocalCache(Position, Buffer.f_GetArray(), ThisTime);

						return Buffer;
					}
				)
			;

			if (ReadAhead == 0)
			{
				auto ReadResult = co_await ReadAheadFutures.f_PopFirst().f_Wrap();
				if (!ReadResult)
					co_return fReturnError(ReadResult.f_GetException());

				co_yield fg_Move(*ReadResult);
			}
			else
				--ReadAhead;

			Position += ThisTime;

			if (_Params.m_fOnProgress)
				_Params.m_fOnProgress(ThisTime, Position - _Params.m_StartPosition, FileSize - _Params.m_StartPosition).f_DiscardResult();
		}

		while (!ReadAheadFutures.f_IsEmpty())
		{
			auto ReadResult = co_await ReadAheadFutures.f_PopFirst().f_Wrap();
			if (!ReadResult)
				co_return fReturnError(ReadResult.f_GetException());

			co_yield fg_Move(*ReadResult);
		}

		co_return {};
	}
}

