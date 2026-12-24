/*
 * C++ wrapper for CanFestival, inspired by the Python canopen package.
 * See COPYING file for copyrights details.
 */

#include "canopen/canopen.hpp"

#include <algorithm>
#include <cstring>
#include <sstream>
#include <thread>

namespace canopen {

namespace {

std::mutex g_registry_mutex;
std::map<CO_Data *, Network *> g_networks;
int g_message_hook_users = 0;

std::string format_node(uint16_t index, uint8_t subindex, uint8_t node_id) {
    std::ostringstream out;
    out << "node 0x" << std::hex << static_cast<unsigned>(node_id)
        << ", index 0x" << index << ", subindex "
        << static_cast<unsigned>(subindex);
    return out.str();
}

} // namespace

SdoError::SdoError(uint16_t index, uint8_t subindex, uint32_t abort_code,
                   const std::string &message)
    : Error(message), index_(index), subindex_(subindex), abort_code_(abort_code) {}

SdoClient::SdoClient(CO_Data &dictionary, uint8_t node_id)
    : d_(&dictionary), node_id_(node_id) {}

std::vector<uint8_t> SdoClient::upload(uint16_t index, uint8_t subindex,
                                       std::chrono::milliseconds timeout) {
    // The AI variant configures the SDO client parameters for node_id_ if needed.
    uint8_t status = readNetworkDictCallbackAI(d_, node_id_, index, subindex, 0, nullptr, 0);
    if (status != 0) {
        throw SdoError(index, subindex, 0,
                       "SDO upload request failed for " + format_node(index, subindex, node_id_));
    }

    std::vector<uint8_t> buffer(SDO_MAX_LENGTH_TRANSFER);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        uint32_t size = static_cast<uint32_t>(buffer.size());
        uint32_t abort_code = 0;
        status = getReadResultNetworkDict(d_, node_id_, buffer.data(), &size, &abort_code);
        if (status == SDO_FINISHED) {
            buffer.resize(std::min<size_t>(size, buffer.size()));
            return buffer;
        }
        if (status == SDO_ABORTED_RCV || status == SDO_ABORTED_INTERNAL ||
            status == SDO_PROVIDED_BUFFER_TOO_SMALL) {
            resetClientSDOLineFromNodeId(d_, node_id_);
            throw SdoError(index, subindex, abort_code,
                           "SDO upload aborted for " + format_node(index, subindex, node_id_));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            resetClientSDOLineFromNodeId(d_, node_id_);
            throw SdoError(index, subindex, SDOABT_TIMED_OUT,
                           "SDO upload timed out for " + format_node(index, subindex, node_id_));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

std::string SdoClient::upload_string(uint16_t index, uint8_t subindex,
                                     std::chrono::milliseconds timeout) {
    auto bytes = upload(index, subindex, timeout);
    while (!bytes.empty() && bytes.back() == 0)
        bytes.pop_back();
    return std::string(bytes.begin(), bytes.end());
}

void SdoClient::download(uint16_t index, uint8_t subindex,
                         const std::vector<uint8_t> &data,
                         std::chrono::milliseconds timeout) {
    if (data.size() > SDO_MAX_LENGTH_TRANSFER) {
        throw SdoError(index, subindex, SDOABT_OUT_OF_MEMORY,
                       "SDO download exceeds SDO_MAX_LENGTH_TRANSFER");
    }

    std::vector<uint8_t> copy(data);
    uint8_t status = writeNetworkDictCallBackAI(
        d_, node_id_, index, subindex, static_cast<uint32_t>(copy.size()),
        0, copy.data(), nullptr, 1, 0);
    if (status != 0) {
        throw SdoError(index, subindex, 0,
                       "SDO download request failed for " + format_node(index, subindex, node_id_));
    }

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        uint32_t abort_code = 0;
        status = getWriteResultNetworkDict(d_, node_id_, &abort_code);
        if (status == SDO_FINISHED)
            return;
        if (status == SDO_ABORTED_RCV || status == SDO_ABORTED_INTERNAL) {
            resetClientSDOLineFromNodeId(d_, node_id_);
            throw SdoError(index, subindex, abort_code,
                           "SDO download aborted for " + format_node(index, subindex, node_id_));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            resetClientSDOLineFromNodeId(d_, node_id_);
            throw SdoError(index, subindex, SDOABT_TIMED_OUT,
                           "SDO download timed out for " + format_node(index, subindex, node_id_));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void SdoClient::download_string(uint16_t index, uint8_t subindex,
                                const std::string &value,
                                std::chrono::milliseconds timeout) {
    download(index, subindex, std::vector<uint8_t>(value.begin(), value.end()), timeout);
}

NmtMaster::NmtMaster(CO_Data &dictionary, uint8_t node_id)
    : d_(&dictionary), node_id_(node_id) {}

State NmtMaster::state() const {
    if (node_id_ >= NMT_MAX_NODE_ID)
        return State::Unknown;
    return static_cast<State>(d_->NMTable[node_id_]);
}

void NmtMaster::command(NmtCommand cmd) {
    if (masterSendNMTstateChange(d_, node_id_, static_cast<uint8_t>(cmd)) != 0)
        throw Error("Failed to send NMT command to node " + std::to_string(node_id_));
}

void NmtMaster::request_state() {
    if (masterRequestNodeState(d_, node_id_) != 0)
        throw Error("Failed to request NMT state of node " + std::to_string(node_id_));
}

RemoteNode::RemoteNode(CO_Data &dictionary, uint8_t node_id)
    : node_id_(node_id), sdo_(dictionary, node_id), nmt_(dictionary, node_id),
      sdo(sdo_), nmt(nmt_) {}

State RemoteNode::state() const {
    return nmt.state();
}

bool RemoteNode::is_alive() const {
    State current = state();
    return current != State::Unknown && current != State::Disconnected;
}

Network::Network() = default;

Network::Network(CO_Data &dictionary, const std::string &busname,
                 const std::string &baudrate) {
    connect(dictionary, busname, baudrate);
}

Network::~Network() {
    try {
        disconnect();
    } catch (...) {
        // Never throw from a destructor.
    }
}

void Network::connect(CO_Data &dictionary, const std::string &busname,
                      const std::string &baudrate) {
    if (connected_)
        throw Error("Network is already connected");
    if (busname.empty() || baudrate.empty())
        throw Error("busname and baudrate must not be empty");

    d_ = &dictionary;
    busname_ = busname;
    baudrate_ = baudrate;

#if defined(_WIN32) && !defined(__CYGWIN__)
    // With NOT_USE_DYNAMIC_LOADING, LoadCanDriver() initializes the compiled-in
    // driver function pointers on Windows.
    if (!LoadCanDriver(nullptr)) {
        d_ = nullptr;
        throw Error("Failed to initialize the compiled-in CAN driver");
    }
#endif

    install_hooks();
    try {
        TimerInit();
        timers_started_ = true;
        s_BOARD board{busname_.c_str(), baudrate_.c_str()};
        if (!canOpen(&board, d_))
            throw Error("canOpen failed for bus '" + busname_ +
                        "' with baudrate '" + baudrate_ + "'");
        connected_ = true;
    } catch (...) {
        if (timers_started_) {
            StopTimerLoop(&Network::timer_exit_trampoline);
            timers_started_ = false;
        }
        remove_hooks();
        d_ = nullptr;
        throw;
    }
}

void Network::disconnect() {
    if (!connected_ && d_ == nullptr)
        return;

    connected_ = false;
    remove_hooks();
    if (d_ != nullptr)
        canClose(d_);
    if (timers_started_) {
        StopTimerLoop(&Network::timer_exit_trampoline);
        timers_started_ = false;
    }
    nodes_.clear();
    d_ = nullptr;
}

RemoteNode &Network::add_node(uint8_t node_id) {
    if (node_id == 0 || node_id >= NMT_MAX_NODE_ID)
        throw Error("Invalid remote node ID: " + std::to_string(node_id));
    auto result = nodes_.emplace(node_id, RemoteNode(*d_, node_id));
    return result.first->second;
}

RemoteNode &Network::get_node(uint8_t node_id) {
    auto it = nodes_.find(node_id);
    if (it == nodes_.end())
        throw Error("Node " + std::to_string(node_id) + " was not added to the network");
    return it->second;
}

bool Network::remove_node(uint8_t node_id) {
    return nodes_.erase(node_id) != 0;
}

void Network::send_message(uint32_t can_id, const std::vector<uint8_t> &data, bool rtr) {
    if (!connected_)
        throw Error("Network is not connected");
    ::Message m{};
    m.cob_id = static_cast<uint16_t>(can_id);
    m.rtr = rtr ? 1 : 0;
    m.len = static_cast<uint8_t>(std::min<size_t>(data.size(), 8));
    if (m.len > 0)
        std::memcpy(m.data, data.data(), m.len);
    if (canSend(d_->canHandle, &m) != 0)
        throw Error("Failed to send CAN message 0x" + std::to_string(can_id));
}

void Network::subscribe(uint32_t can_id, MessageCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    subscriptions_[can_id].push_back(std::move(callback));
}

void Network::unsubscribe(uint32_t can_id) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    subscriptions_.erase(can_id);
}

void Network::send_sync() {
    send_message(0x80, {}, false);
}

State Network::state() const {
    return d_ ? static_cast<State>(getState(d_)) : State::Unknown;
}

void Network::set_state(State new_state) {
    if (!connected_)
        throw Error("Network is not connected");
    setState(d_, static_cast<e_nodeState>(new_state));
}

uint8_t Network::node_id() const {
    return d_ ? getNodeId(d_) : 0;
}

CO_Data &Network::dictionary() {
    if (!d_)
        throw Error("Network is not connected");
    return *d_;
}

void Network::on_bootup(BootupCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    bootup_callback_ = std::move(callback);
}

void Network::on_state_change(StateChangeCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    state_change_callback_ = std::move(callback);
}

void Network::on_heartbeat_error(BootupCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    heartbeat_error_callback_ = std::move(callback);
}

void Network::install_hooks() {
    {
        std::lock_guard<std::mutex> lock(g_registry_mutex);
        g_networks[d_] = this;
        if (g_message_hook_users++ == 0)
            setCanMessageHook(&Network::message_hook, nullptr);
    }
    saved_bootup_ = d_->post_SlaveBootup;
    saved_state_change_ = d_->post_SlaveStateChange;
    saved_heartbeat_error_ = d_->heartbeatError;
    d_->post_SlaveBootup = &Network::bootup_trampoline;
    d_->post_SlaveStateChange = &Network::state_change_trampoline;
    d_->heartbeatError = &Network::heartbeat_error_trampoline;
}

void Network::remove_hooks() {
    if (!d_)
        return;
    d_->post_SlaveBootup = saved_bootup_;
    d_->post_SlaveStateChange = saved_state_change_;
    d_->heartbeatError = saved_heartbeat_error_;
    saved_bootup_ = nullptr;
    saved_state_change_ = nullptr;
    saved_heartbeat_error_ = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_registry_mutex);
        g_networks.erase(d_);
        if (g_message_hook_users > 0 && --g_message_hook_users == 0)
            setCanMessageHook(nullptr, nullptr);
    }
}

void Network::dispatch_message(const ::Message *m) {
    std::map<uint32_t, std::vector<MessageCallback>> snapshot;
    {
        std::lock_guard<std::mutex> lock(callbacks_mutex_);
        if (subscriptions_.empty())
            return;
        auto exact = subscriptions_.find(static_cast<uint32_t>(m->cob_id));
        if (exact != subscriptions_.end())
            snapshot[exact->first] = exact->second;
        auto all = subscriptions_.find(0xFFFFFFFFU);
        if (all != subscriptions_.end())
            snapshot[all->first] = all->second;
    }
    if (snapshot.empty())
        return;

    Message frame;
    frame.cob_id = m->cob_id;
    frame.rtr = m->rtr != 0;
    uint8_t len = std::min<uint8_t>(m->len, sizeof(m->data));
    frame.data.assign(m->data, m->data + len);

    for (const auto &entry : snapshot)
        for (const auto &callback : entry.second)
            callback(frame);
}

void Network::message_hook(void *, const ::Message *m) {
    std::vector<Network *> targets;
    {
        std::lock_guard<std::mutex> lock(g_registry_mutex);
        targets.reserve(g_networks.size());
        for (const auto &entry : g_networks)
            targets.push_back(entry.second);
    }
    for (Network *network : targets)
        network->dispatch_message(m);
}

Network *Network::find_network(CO_Data *d) {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    auto it = g_networks.find(d);
    return it != g_networks.end() ? it->second : nullptr;
}

void Network::bootup_trampoline(CO_Data *d, uint8_t node_id) {
    Network *network = find_network(d);
    if (!network)
        return;
    BootupCallback callback;
    {
        std::lock_guard<std::mutex> lock(network->callbacks_mutex_);
        callback = network->bootup_callback_;
    }
    if (callback)
        callback(node_id);
}

void Network::state_change_trampoline(CO_Data *d, uint8_t node_id, e_nodeState new_state) {
    Network *network = find_network(d);
    if (!network)
        return;
    StateChangeCallback callback;
    {
        std::lock_guard<std::mutex> lock(network->callbacks_mutex_);
        callback = network->state_change_callback_;
    }
    if (callback)
        callback(node_id, static_cast<State>(new_state));
}

void Network::heartbeat_error_trampoline(CO_Data *d, uint8_t node_id) {
    Network *network = find_network(d);
    if (!network)
        return;
    BootupCallback callback;
    {
        std::lock_guard<std::mutex> lock(network->callbacks_mutex_);
        callback = network->heartbeat_error_callback_;
    }
    if (callback)
        callback(node_id);
}

void Network::timer_exit_trampoline(CO_Data *, uint32_t) {}

} // namespace canopen
