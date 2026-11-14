#include "test_framework.h"
#include "Shared/network_msg.h"
#include "Shared/luck_difficulty.h"

TEST(MobInfoProtocolPreservesRequestIdentityAndPayload)
{
    const std::array<uint8_t, 8> bytes{0xf6, 0xef, 0xcd, 0xab, 0x89, 0x34, 0x12, 10};
    bool ok = false; auto request = ClientMobInfoRequest::parse(bytes.data(), bytes.size(), &ok);
    CHECK(ok && request.request_id == 0x89abcdef && request.mob_type == 0x1234 && request.rarity == 10);
    for (size_t size = 0; size < bytes.size(); ++size) { ClientMobInfoRequest::parse(bytes.data(), size, &ok); CHECK(!ok); }
    ServerMessage message; message.type = ServerMessage::Type::MobInfo;
    message.service_payload = R"({"schema":1,"requestId":2309737967,"available":true})";
    std::vector<uint8_t> packed(ServerMessage::GetPackedSize(message));
    CHECK(ServerMessage::pack(message, packed.data()) == packed.size());
    const auto restored = ServerMessage::parse(packed.data(), packed.size());
    CHECK(restored.type == message.type && restored.service_payload == message.service_payload);
    for (size_t size = 0; size < packed.size(); ++size) CHECK(ServerMessage::parse(packed.data(), size).type != message.type);
}

TEST(NativeRuntimeValuesRoundTripAndRejectTruncation)
{
    ServerEntitySnap source;
    source.entity_id=42;source.generation=9;source.entity_type=140;source.runtime_value=3.e10f;
    source.presentation.Begin(EEntityAnimation::Idle,0,0,6);
    source.flags=static_cast<uint16_t>(ServerEntityFlag::Owner);
    SOwnerPetalSlot slot;slot.petal_type=123;slot.rarity=10;slot.visual_type=SOwnerPetalSlot::EVisualType::CounterFloat;
    SOwnerPetalSlot::SCopy copy;copy.state=SOwnerPetalSlot::ECopyState::Alive;copy.progress=255;copy.visual_number=3.e10f;
    slot.copies.push_back(copy);source.primary_slots.push_back(slot);
    std::vector<uint8_t> bytes(ServerEntitySnap::GetPackedSize(source));size_t offset=0;
    ServerEntitySnap::pack(source,bytes.data(),offset);
    CHECK(offset==bytes.size()&&bytes.front()==server_entity_snap_full_runtime);
    ServerEntitySnap restored;offset=0;CHECK(ServerEntitySnap::parse(bytes.data(),bytes.size(),offset,restored));
    CHECK(offset==bytes.size()&&restored.runtime_value==source.runtime_value);
    CHECK(restored.presentation.variant==6&&restored.primary_slots.size()==1);
    if(restored.primary_slots.size()==1)CHECK(restored.primary_slots[0].copies[0].visual_number==copy.visual_number);
    for(size_t size=0;size<bytes.size();++size){offset=0;CHECK(!ServerEntitySnap::parse(bytes.data(),size,offset,restored));}
    source.runtime_value.reset();source.primary_slots.clear();source.flags=0;source.presentation={};
    bytes.resize(ServerEntitySnap::GetPackedSize(source));offset=0;ServerEntitySnap::pack(source,bytes.data(),offset);
    offset=0;CHECK(ServerEntitySnap::parse(bytes.data(),bytes.size(),offset,restored));CHECK(!restored.runtime_value&&restored.primary_slots.empty());
}

TEST(NativeCloverDifficultyHasSpecifiedAnchorsAndDecliningSlope)
{
    CHECK_NEAR(CloverDifficultyBonus(10),2.5,.00001);CHECK_NEAR(CloverDifficultyBonus(100),5,.00001);
    CHECK(CloverDifficultyBonus(0)==0&&CloverDifficultyBonus(-1)==0&&CloverDifficultyBonus(.001f)>0);
    CHECK(CloverDifficultyBonus(11)-CloverDifficultyBonus(10)>CloverDifficultyBonus(101)-CloverDifficultyBonus(100));
}

TEST(NativeSegmentIdentityRoundTripsAndChangesDelta)
{
    for (const bool with_value : {false,true})
    {
        ServerEntitySnap source;source.entity_id=43;source.generation=123;source.entity_type=58;
        source.segment=SEntitySegmentSnap{42,UINT64_C(0xfedcba9876543210),9};
        if(with_value)source.runtime_value=12.5f;
        CHECK(!ServerEntitySnap::CanPackCompact(source,{},0));
        std::vector<uint8_t> bytes(ServerEntitySnap::GetPackedSize(source));size_t offset=0;
        ServerEntitySnap::pack(source,bytes.data(),offset);
        CHECK(offset==bytes.size()&&bytes[0]==server_entity_snap_full_segment);
        ServerEntitySnap parsed;offset=0;CHECK(ServerEntitySnap::parse(bytes.data(),bytes.size(),offset,parsed));
        CHECK(offset==bytes.size()&&parsed.segment==source.segment&&parsed.runtime_value==source.runtime_value);
        CHECK(SameServerEntitySnap(source,parsed));
        ++parsed.segment->root_generation;CHECK(!SameServerEntitySnap(source,parsed));
        for(size_t size=0;size<bytes.size();++size){offset=0;CHECK(!ServerEntitySnap::parse(bytes.data(),size,offset,parsed));}
        source.segment.reset();source.runtime_value.reset();
        bytes.resize(ServerEntitySnap::GetPackedSize(source));offset=0;ServerEntitySnap::pack(source,bytes.data(),offset);
        offset=0;CHECK(ServerEntitySnap::parse(bytes.data(),bytes.size(),offset,parsed));CHECK(!parsed.segment&&!parsed.runtime_value);
    }
}
