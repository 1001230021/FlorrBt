#include "test_framework.h"
#include "Shared/network_msg.h"
#include "Shared/luck_difficulty.h"

TEST(DetachmentSnapshotCarriesSignedBandageDebt)
{
    ServerEntitySnap source;
    source.entity_id = 42;
    source.generation = 7;
    source.entity_type = 3;
    source.flags = static_cast<std::uint16_t>(ServerEntityFlag::Owner);
    for (const float debt : {-2.75f, 0.f, 8.25f})
    {
        source.pallid = SEntityPallidSnap{0, 1, 170, 24, debt};
        std::vector<std::uint8_t> bytes(ServerEntitySnap::GetPackedSize(source));
        std::size_t offset = 0;
        ServerEntitySnap::pack(source, bytes.data(), offset);
        CHECK(offset == bytes.size());
        ServerEntitySnap restored;
        offset = 0;
        CHECK(ServerEntitySnap::parse(bytes.data(), bytes.size(), offset, restored));
        CHECK(restored.pallid == source.pallid);
        for (std::size_t size = 0; size < bytes.size(); ++size)
        {
            offset = 0;
            CHECK(!ServerEntitySnap::parse(bytes.data(), size, offset, restored));
        }
    }
}

TEST(DetachmentFieldProtocolRoundTripsScopedSignedConcentrationChunks)
{
    ServerMessage source;
    source.type = ServerMessage::Type::DetachmentField;
    source.world_id = 17; source.world_generation = 0x1020304050607080ULL;
    source.field_plane = 1; source.field_sequence = 93; source.field_cell_size = 64;
    source.field_background = 153; source.field_baseline = true;
    source.field_batch_begin = true; source.field_batch_end = true;
    ServerMessage::SDetachmentFieldChunk chunk;
    chunk.x = -2; chunk.y = 7;
    for (std::size_t i = 0; i < chunk.values.size(); ++i)
        chunk.values[i] = static_cast<std::int16_t>((static_cast<int>(i) - 128) * 255);
    source.field_chunks.push_back(chunk);
    std::vector<std::uint8_t> bytes(ServerMessage::GetPackedSize(source));
    CHECK(ServerMessage::pack(source, bytes.data()) == bytes.size());
    CHECK(bytes.size() == 24 + 516 && (bytes[21] & 8) != 0);
    const auto restored = ServerMessage::parse(bytes.data(), bytes.size());
    CHECK(restored.type == ServerMessage::Type::DetachmentField);
    CHECK(restored.world_id == source.world_id && restored.world_generation == source.world_generation);
    CHECK(restored.field_plane == 1 && restored.field_cell_size == 64 && restored.field_background == 153);
    CHECK(restored.field_sequence == 93 && restored.field_baseline && restored.field_batch_begin && restored.field_batch_end);
    CHECK(restored.field_chunks.size() == 1);
    if (!restored.field_chunks.empty()) CHECK(restored.field_chunks.front().x == -2 &&
        restored.field_chunks.front().y == 7 && restored.field_chunks.front().values == chunk.values);
    for (std::size_t size = 0; size < bytes.size(); ++size)
        CHECK(ServerMessage::parse(bytes.data(), size).type != ServerMessage::Type::DetachmentField);
    std::vector<std::uint8_t> legacy(24 + 260, source.field_background);
    std::copy_n(bytes.begin(), 28, legacy.begin());
    legacy[21] &= ~8u;
    legacy[28] = 255;
    legacy[29] = 0;
    const auto migrated = ServerMessage::parse(legacy.data(), legacy.size());
    CHECK(migrated.type == ServerMessage::Type::DetachmentField);
    CHECK(migrated.field_chunks.size() == 1);
    if (!migrated.field_chunks.empty())
    {
        CHECK_NEAR(migrated.field_chunks[0].values[0] / 32767.0, .4, .00002);
        CHECK_NEAR(migrated.field_chunks[0].values[1] / 32767.0, -.6, .00002);
        CHECK(migrated.field_chunks[0].values[2] == 0);
    }
    source.field_chunks.assign(65, chunk);
    CHECK(ServerMessage::GetPackedSize(source) == 0);
    source.field_chunks.resize(1);
    source.field_chunks.push_back(chunk);
    CHECK(ServerMessage::GetPackedSize(source) == 0);
    source.field_chunks.resize(1);
    source.field_chunks[0].values[0] = (std::numeric_limits<std::int16_t>::min)();
    CHECK(ServerMessage::GetPackedSize(source) == 0);
    source.field_chunks.clear();
    source.field_baseline = false;
    bytes.resize(ServerMessage::GetPackedSize(source));
    CHECK(bytes.size() == 24);
    CHECK(ServerMessage::pack(source, bytes.data()) == bytes.size());
    CHECK(ServerMessage::parse(bytes.data(), bytes.size()).type == ServerMessage::Type::DetachmentField);
}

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
    copy.motion_x=100;copy.motion_vx=-8;copy.residual_y=7;copy.residual_vy=3;copy.hurt_flash_centiseconds=9;copy.hurt_flash_sequence=65530;
    slot.copies.push_back(copy);source.primary_slots.push_back(slot);
    std::vector<uint8_t> bytes(ServerEntitySnap::GetPackedSize(source));size_t offset=0;
    ServerEntitySnap::pack(source,bytes.data(),offset);
    CHECK(offset==bytes.size()&&bytes.front()==server_entity_snap_full_runtime);
    ServerEntitySnap restored;offset=0;CHECK(ServerEntitySnap::parse(bytes.data(),bytes.size(),offset,restored));
    CHECK(offset==bytes.size()&&restored.runtime_value==source.runtime_value);
    CHECK(restored.presentation.variant==6&&restored.primary_slots.size()==1);
    if(restored.primary_slots.size()==1){CHECK(restored.primary_slots[0].copies[0].visual_number==copy.visual_number);
        CHECK(restored.primary_slots[0].copies[0].motion_x==100&&restored.primary_slots[0].copies[0].motion_vx==-8);
        CHECK(restored.primary_slots[0].copies[0].residual_y==7&&restored.primary_slots[0].copies[0].residual_vy==3);
        CHECK(restored.primary_slots[0].copies[0].hurt_flash_centiseconds==9);
        CHECK(restored.primary_slots[0].copies[0].hurt_flash_sequence==65530);}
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

TEST(RegistrationInvitationsRoundTripWithoutChangingLoginOrBindingPackets)
{
    for (const auto mode : {ClientAuthRequest::Mode::Register, ClientAuthRequest::Mode::AccountRegister})
    {
        ClientAuthRequest request; request.mode = mode; request.name = "invited"; request.password = "password";
        request.invitation_code = "Az09bC";
        request.code = "unused-email-code";
        std::vector<uint8_t> bytes(ClientAuthRequest::GetPackedSize(request));
        CHECK(ClientAuthRequest::pack(request, bytes.data()) == bytes.size());
        CHECK(bytes[5] == 6);
        bool ok = false; const auto restored = ClientAuthRequest::parse(bytes.data(), bytes.size(), &ok);
        CHECK(ok && restored.mode == mode && restored.invitation_code == request.invitation_code && restored.code.empty());
        for (size_t size = 0; size < bytes.size(); ++size)
        { ClientAuthRequest::parse(bytes.data(), size, &ok); CHECK(!ok); }
        auto concatenated = bytes; concatenated.insert(concatenated.end(), bytes.begin(), bytes.end());
        CHECK(ClientAuthRequest::GetPacketSize(concatenated.data(), concatenated.size()) == bytes.size());
        ClientAuthRequest::parse(concatenated.data(), concatenated.size(), &ok); CHECK(!ok);
        bytes.back() = '!'; ClientAuthRequest::parse(bytes.data(), bytes.size(), &ok); CHECK(!ok);
        for (const auto& invalid : {std::string("short"), std::string("longer7"), std::string("abc-12"), std::string("\xc3\xa9" "1234")})
        {
            request.invitation_code = invalid;
            CHECK(ClientAuthRequest::GetPackedSize(request) == 0);
            CHECK(ClientAuthRequest::pack(request, bytes.data()) == 0);
        }
        request.invitation_code.clear();
        bytes.resize(ClientAuthRequest::GetPackedSize(request));
        CHECK(ClientAuthRequest::pack(request, bytes.data()) == bytes.size() && bytes[5] == 0);
        const auto uninvited = ClientAuthRequest::parse(bytes.data(), bytes.size(), &ok);
        CHECK(ok && uninvited.invitation_code.empty());
    }
    for (const auto mode : {ClientAuthRequest::Mode::Login, ClientAuthRequest::Mode::AccountLogin, ClientAuthRequest::Mode::ConfirmBinding})
    {
        ClientAuthRequest request; request.mode = mode; request.name = "existing";
        request.code = mode == ClientAuthRequest::Mode::ConfirmBinding ? "12345678" : "";
        request.invitation_code = "unused-invitation";
        std::vector<uint8_t> bytes(ClientAuthRequest::GetPackedSize(request));
        CHECK(ClientAuthRequest::pack(request, bytes.data()) == bytes.size());
        bool ok = false; const auto restored = ClientAuthRequest::parse(bytes.data(), bytes.size(), &ok);
        CHECK(ok && restored.invitation_code.empty() && restored.code == request.code);
        request.invitation_code.clear();
        std::vector<uint8_t> ordinary(ClientAuthRequest::GetPackedSize(request));
        CHECK(ClientAuthRequest::pack(request, ordinary.data()) == ordinary.size());
        CHECK(bytes == ordinary);
    }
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
