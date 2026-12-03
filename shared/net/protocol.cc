#include "shared/pch.hh"

#include "shared/net/protocol.hh"

#include "core/buffer.hh"

#include "shared/net/packet_auth.hh"
#include "shared/net/packet_cvar.hh"
#include "shared/net/packet_entity.hh"
#include "shared/net/packet_msg.hh"
#include "shared/net/packet_player.hh"
#include "shared/net/packet_session.hh"
#include "shared/net/packet_status.hh"
#include "shared/net/packet_world.hh"

static enet_uint32 channel_of(packet::packet_type type)
{
    switch(type) {
        case packet::WORLD_REQUEST_CHUNK:
        case packet::WORLD_CHUNK_BLOCKS:
        case packet::WORLD_CHUNK_BIOMES:
        case packet::WORLD_CHUNK_LIGHT:
            // Blocks, biomes and light share a channel on purpose: a light packet is only
            // meaningful after the chunk it belongs to, and only one sequence guarantees that order
            return protocol::CHANNEL_WORLD;

        default:
            break;
    }

    return protocol::CHANNEL_DEFAULT;
}

static void common_broadcast(ENetPacket* packet, ENetHost* host, ENetPeer* except, enet_uint32 channel)
{
    assert(host);

    if(packet) {
        if(except) {
            for(unsigned int i = 0; i < host->peerCount; ++i) {
                if(host->peers[i].state == ENET_PEER_STATE_CONNECTED) {
                    if(&host->peers[i] == except) {
                        continue;
                    }

                    enet_peer_send(&host->peers[i], channel, packet);
                }
            }
        }
        else {
            enet_host_broadcast(host, channel, packet);
        }
    }
}

static void common_send(ENetPacket* packet, ENetPeer* peer, enet_uint32 channel)
{
    assert(peer);

    if(packet) {
        enet_peer_send(peer, channel, packet);
    }
}

template<typename T>
static void decode_packet(entt::dispatcher& dispatcher, T& packet, ReadBuffer& buffer, ENetPeer* peer)
{
    T::decode(packet, buffer);

    if(buffer.failed()) {
        return;
    }

    packet.peer = peer;

    dispatcher.trigger(static_cast<const T&>(packet));
}

void protocol::decode(entt::dispatcher& dispatcher, const ENetPacket* packet, ENetPeer* peer)
{
    static ReadBuffer buffer;

    static packet::Status_Request status_request;
    static packet::Status_Response status_response;
    static packet::Auth_Request auth_request;
    static packet::Auth_Challenge auth_challenge;
    static packet::Auth_Response auth_response;
    static packet::Auth_Admission auth_admission;
    static packet::Session_Disconnect session_disconnect;
    static packet::World_Request world_request_chunk;
    static packet::World_Blocks world_chunk_blocks;
    static packet::World_Biomes world_chunk_biomes;
    static packet::World_Columns world_chunk_columns;
    static packet::World_Light world_chunk_light;
    static packet::World_SetBlock world_set_block;
    static packet::World_Column world_column;
    static packet::World_Timings world_timings;
    static packet::World_Info world_info;
    static packet::Cvar_ServerVars cvar_server_vars;
    static packet::Cvar_ServerCmds cvar_server_cmds;
    static packet::Cvar_Command cvar_command;
    static packet::Msg_Log msg_log;
    static packet::Player_AttackE player_attack_e;
    static packet::Player_AttackB player_attack_b;
    static packet::Player_InteractE player_interact_e;
    static packet::Player_InteractB player_interact_b;
    static packet::Player_MoveData player_move_data;
    static packet::Entity_Spawn entity_spawn;
    static packet::Entity_Patch entity_patch;
    static packet::Entity_Remove entity_remove;
    static packet::Entity_Client entity_client;

    assert(packet);
    assert(peer);

    buffer.reset(packet);

    auto id = buffer.read<std::uint16_t>();
    auto type = static_cast<packet::packet_type>(id);

    switch(type) {
        case packet::Status_Request::TYPE:
            decode_packet(dispatcher, status_request, buffer, peer);
            break;

        case packet::Status_Response::TYPE:
            decode_packet(dispatcher, status_response, buffer, peer);
            break;

        case packet::Auth_Request::TYPE:
            decode_packet(dispatcher, auth_request, buffer, peer);
            break;

        case packet::Auth_Challenge::TYPE:
            decode_packet(dispatcher, auth_challenge, buffer, peer);
            break;

        case packet::Auth_Response::TYPE:
            decode_packet(dispatcher, auth_response, buffer, peer);
            break;

        case packet::Auth_Admission::TYPE:
            decode_packet(dispatcher, auth_admission, buffer, peer);
            break;

        case packet::Session_Disconnect::TYPE:
            decode_packet(dispatcher, session_disconnect, buffer, peer);
            break;

        case packet::World_Request::TYPE:
            decode_packet(dispatcher, world_request_chunk, buffer, peer);
            break;

        case packet::World_Blocks::TYPE:
            decode_packet(dispatcher, world_chunk_blocks, buffer, peer);
            break;

        case packet::World_Biomes::TYPE:
            decode_packet(dispatcher, world_chunk_biomes, buffer, peer);
            break;

        case packet::World_Columns::TYPE:
            decode_packet(dispatcher, world_chunk_columns, buffer, peer);
            break;

        case packet::World_Light::TYPE:
            decode_packet(dispatcher, world_chunk_light, buffer, peer);
            break;

        case packet::World_SetBlock::TYPE:
            decode_packet(dispatcher, world_set_block, buffer, peer);
            break;

        case packet::World_Column::TYPE:
            decode_packet(dispatcher, world_column, buffer, peer);
            break;

        case packet::World_Timings::TYPE:
            decode_packet(dispatcher, world_timings, buffer, peer);
            break;

        case packet::World_Info::TYPE:
            decode_packet(dispatcher, world_info, buffer, peer);
            break;

        case packet::Cvar_ServerVars::TYPE:
            decode_packet(dispatcher, cvar_server_vars, buffer, peer);
            break;

        case packet::Cvar_ServerCmds::TYPE:
            decode_packet(dispatcher, cvar_server_cmds, buffer, peer);
            break;

        case packet::Cvar_Command::TYPE:
            decode_packet(dispatcher, cvar_command, buffer, peer);
            break;

        case packet::Msg_Log::TYPE:
            decode_packet(dispatcher, msg_log, buffer, peer);
            break;

        case packet::Player_AttackE::TYPE:
            decode_packet(dispatcher, player_attack_e, buffer, peer);
            break;

        case packet::Player_AttackB::TYPE:
            decode_packet(dispatcher, player_attack_b, buffer, peer);
            break;

        case packet::Player_InteractE::TYPE:
            decode_packet(dispatcher, player_interact_e, buffer, peer);
            break;

        case packet::Player_InteractB::TYPE:
            decode_packet(dispatcher, player_interact_b, buffer, peer);
            break;

        case packet::Player_MoveData::TYPE:
            decode_packet(dispatcher, player_move_data, buffer, peer);
            break;

        case packet::Entity_Spawn::TYPE:
            decode_packet(dispatcher, entity_spawn, buffer, peer);
            break;

        case packet::Entity_Patch::TYPE:
            decode_packet(dispatcher, entity_patch, buffer, peer);
            break;

        case packet::Entity_Remove::TYPE:
            decode_packet(dispatcher, entity_remove, buffer, peer);
            break;

        case packet::Entity_Client::TYPE:
            decode_packet(dispatcher, entity_client, buffer, peer);
            break;

        default:
            msg::log_debug("dropping a packet of unknown type {}", id);
            return;
    }

    if(buffer.failed()) {
        msg::log_debug("dropping a truncated packet");
    }
}

template<typename T>
void protocol::broadcast(const T& packet, ENetHost* host, ENetPeer* except)
{
    static WriteBuffer buffer;

    assert(host);

    buffer.reset();
    buffer.write<std::uint16_t>(static_cast<std::uint16_t>(T::TYPE));
    T::encode(packet, buffer);

    auto enet_packet = buffer.to_packet(ENET_PACKET_FLAG_RELIABLE);
    common_broadcast(enet_packet, host, except, channel_of(T::TYPE));
}

template void protocol::broadcast<packet::Status_Request>(const packet::Status_Request& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Status_Response>(const packet::Status_Response& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Auth_Request>(const packet::Auth_Request& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Auth_Challenge>(const packet::Auth_Challenge& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Auth_Response>(const packet::Auth_Response& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Auth_Admission>(const packet::Auth_Admission& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Session_Disconnect>(const packet::Session_Disconnect& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Request>(const packet::World_Request& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Blocks>(const packet::World_Blocks& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Biomes>(const packet::World_Biomes& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Columns>(const packet::World_Columns& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Column>(const packet::World_Column& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Light>(const packet::World_Light& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_SetBlock>(const packet::World_SetBlock& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Timings>(const packet::World_Timings& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::World_Info>(const packet::World_Info& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Cvar_ServerVars>(const packet::Cvar_ServerVars& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Cvar_ServerCmds>(const packet::Cvar_ServerCmds& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Cvar_Command>(const packet::Cvar_Command& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Msg_Log>(const packet::Msg_Log& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Player_AttackE>(const packet::Player_AttackE& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Player_AttackB>(const packet::Player_AttackB& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Player_InteractE>(const packet::Player_InteractE& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Player_InteractB>(const packet::Player_InteractB& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Entity_Spawn>(const packet::Entity_Spawn& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Entity_Patch>(const packet::Entity_Patch& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Entity_Remove>(const packet::Entity_Remove& packet, ENetHost* host, ENetPeer* except);
template void protocol::broadcast<packet::Entity_Client>(const packet::Entity_Client& packet, ENetHost* host, ENetPeer* except);

template<typename T>
void protocol::send(const T& packet, ENetPeer* peer)
{
    static WriteBuffer buffer;

    assert(peer);

    buffer.reset();
    buffer.write<std::uint16_t>(static_cast<std::uint16_t>(T::TYPE));
    T::encode(packet, buffer);

    auto enet_packet = buffer.to_packet(ENET_PACKET_FLAG_RELIABLE);
    common_send(enet_packet, peer, channel_of(T::TYPE));
}

template void protocol::send<packet::Status_Request>(const packet::Status_Request& packet, ENetPeer* peer);
template void protocol::send<packet::Status_Response>(const packet::Status_Response& packet, ENetPeer* peer);
template void protocol::send<packet::Auth_Request>(const packet::Auth_Request& packet, ENetPeer* peer);
template void protocol::send<packet::Auth_Challenge>(const packet::Auth_Challenge& packet, ENetPeer* peer);
template void protocol::send<packet::Auth_Response>(const packet::Auth_Response& packet, ENetPeer* peer);
template void protocol::send<packet::Auth_Admission>(const packet::Auth_Admission& packet, ENetPeer* peer);
template void protocol::send<packet::Session_Disconnect>(const packet::Session_Disconnect& packet, ENetPeer* peer);
template void protocol::send<packet::World_Request>(const packet::World_Request& packet, ENetPeer* peer);
template void protocol::send<packet::World_Blocks>(const packet::World_Blocks& packet, ENetPeer* peer);
template void protocol::send<packet::World_Biomes>(const packet::World_Biomes& packet, ENetPeer* peer);
template void protocol::send<packet::World_Columns>(const packet::World_Columns& packet, ENetPeer* peer);
template void protocol::send<packet::World_Column>(const packet::World_Column& packet, ENetPeer* peer);
template void protocol::send<packet::World_Light>(const packet::World_Light& packet, ENetPeer* peer);
template void protocol::send<packet::World_SetBlock>(const packet::World_SetBlock& packet, ENetPeer* peer);
template void protocol::send<packet::World_Timings>(const packet::World_Timings& packet, ENetPeer* peer);
template void protocol::send<packet::World_Info>(const packet::World_Info& packet, ENetPeer* peer);
template void protocol::send<packet::Cvar_ServerVars>(const packet::Cvar_ServerVars& packet, ENetPeer* peer);
template void protocol::send<packet::Cvar_ServerCmds>(const packet::Cvar_ServerCmds& packet, ENetPeer* peer);
template void protocol::send<packet::Cvar_Command>(const packet::Cvar_Command& packet, ENetPeer* peer);
template void protocol::send<packet::Msg_Log>(const packet::Msg_Log& packet, ENetPeer* peer);
template void protocol::send<packet::Player_AttackE>(const packet::Player_AttackE& packet, ENetPeer* peer);
template void protocol::send<packet::Player_AttackB>(const packet::Player_AttackB& packet, ENetPeer* peer);
template void protocol::send<packet::Player_InteractE>(const packet::Player_InteractE& packet, ENetPeer* peer);
template void protocol::send<packet::Player_InteractB>(const packet::Player_InteractB& packet, ENetPeer* peer);
template void protocol::send<packet::Player_MoveData>(const packet::Player_MoveData& packet, ENetPeer* peer);
template void protocol::send<packet::Entity_Spawn>(const packet::Entity_Spawn& packet, ENetPeer* peer);
template void protocol::send<packet::Entity_Patch>(const packet::Entity_Patch& packet, ENetPeer* peer);
template void protocol::send<packet::Entity_Remove>(const packet::Entity_Remove& packet, ENetPeer* peer);
template void protocol::send<packet::Entity_Client>(const packet::Entity_Client& packet, ENetPeer* peer);
