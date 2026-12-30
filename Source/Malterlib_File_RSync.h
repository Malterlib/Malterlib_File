// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NFile
{
	enum ERSyncFlag
	{
		ERSyncFlag_None                   = 0
		, ERSyncFlag_ClientTruncateOutput = DMibBit(0)
		, ERSyncFlag_UseSHA256            = DMibBit(1)
	};

	struct CRSyncServer
	{
		CRSyncServer(NStream::CBinaryStream &_FileToSend, uint32 _MaxPacketSize, ERSyncFlag _Flags = ERSyncFlag_None);
		~CRSyncServer();

		void f_SetSyncStream(NStream::CBinaryStream *_pFileToSend);

		bool f_ProcessPacket(NContainer::CIOByteVector const &_ClientData, NContainer::CIOByteVector &_ToSendToClient, NFunction::TCFunction<void ()> const &_fCheckAbort);

	private:
		struct CImplementation;
		NStorage::TCUniquePointer<CImplementation> mp_pImpl;
	};

	struct CRSyncClient
	{
		CRSyncClient
			(
				NStream::CBinaryStream &_OldFile
				, NStream::CBinaryStream &_NewFile
				, uint32 _MinChunkSize
				, uint32 _MaxChunkSize
				, uint32 _MaxPacketSize
				, uint32 _MaxQueue
				, NStream::CBinaryStream *_pTempStream = nullptr
				, ERSyncFlag _Flags = ERSyncFlag_ClientTruncateOutput
				, uint64 _ExpectedFileSize = 0
				, uint64 _MaxFirstReplySize = 0
			)
		;
		~CRSyncClient();

		auto f_ProcessPacket
			(
				NContainer::CIOByteVector const &_ServerData
				, NContainer::CIOByteVector &_ToSendToServer
				, bool &_bWantOneMoreProcess
				, NFunction::TCFunction<void ()> const &_fCheckAbort
			)
			-> bool
		;
		uint64 f_GetRawBytes();
		void f_GetProgress(uint32 &_Stage, uint32 &_Stages, uint64 &_BytesTransfered, uint64 &_TotalBytes);

	private:
		struct CImplementation;
		NStorage::TCUniquePointer<CImplementation> mp_pImpl;
	};

	struct CRSyncReplyQueue
	{
		uint64 f_AddRequest();
		void f_AddReply(uint64 _iRequest, NContainer::CIOByteVector &&_Reply);
		NStorage::TCOptional<NContainer::CIOByteVector> f_TakeReply();

	private:
		NContainer::TCMap<uint64, NContainer::CIOByteVector> mp_Replies;
		uint64 mp_nRequests = 0;
		uint64 mp_nTakenReplies = 0;
	};
}

#ifndef DMibPNoShortCuts
using namespace NMib::NFile;
#endif
