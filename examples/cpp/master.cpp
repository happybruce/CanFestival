/*
 * Example of the C++ wrapper with a python-canopen-like API.
 *
 * Usage:
 *   cpp_master <slave_node_id> [busname [baudrate]]
 *
 * Defaults: busname "1" on Windows (PCAN_USBBUS1), "vcan0" on Linux;
 *           baudrate "125K".
 */

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

#include "canopen/canopen.hpp"

#if defined(_WIN32)
extern "C" CO_Data win32test_Data;
static CO_Data &g_dictionary = win32test_Data;
static const char *kDefaultBus = "1";
#else
extern "C" CO_Data masterdic_Data;
static CO_Data &g_dictionary = masterdic_Data;
static const char *kDefaultBus = "vcan0";
#endif

int main(int argc, char *argv[]) {
    if (argc < 2) {
        std::cout << "USAGE: cpp_master <slave_node_id> [busname [baudrate]]\n";
        return 1;
    }

    const int node_id = std::atoi(argv[1]);
    if (node_id < 1 || node_id > 127) {
        std::cerr << "ERROR: slave_node_id must be in 1..127\n";
        return 1;
    }
    const std::string busname = argc > 2 ? argv[2] : kDefaultBus;
    const std::string baudrate = argc > 3 ? argv[3] : "125K";

    try {
        canopen::Network network(g_dictionary, busname, baudrate);
        setNodeId(&g_dictionary, 1);
        network.set_state(canopen::State::PreOperational);
        network.set_state(canopen::State::Operational);

        network.on_bootup([](uint8_t id) {
            std::cout << "Bootup from node " << static_cast<unsigned>(id) << "\n";
        });
        network.on_state_change([](uint8_t id, canopen::State state) {
            std::cout << "Node " << static_cast<unsigned>(id)
                      << " state: " << static_cast<unsigned>(state) << "\n";
        });

        auto &node = network.add_node(static_cast<uint8_t>(node_id));
        node.nmt.start();

        const auto timeout = std::chrono::milliseconds(500);
        try {
            auto device_type = node.sdo.upload_integer<uint32_t>(0x1000, 0, timeout);
            std::cout << "Node " << node_id << " device type: 0x" << std::hex
                      << device_type << std::dec << "\n";
            auto device_name = node.sdo.upload_string(0x1008, 0, timeout);
            std::cout << "Node " << node_id << " device name: " << device_name << "\n";
        } catch (const canopen::SdoError &e) {
            std::cout << "SDO upload failed (abort 0x" << std::hex << e.abort_code()
                      << std::dec << "): " << e.what() << "\n";
        }

        network.send_sync();
        std::cout << "Local state: " << static_cast<unsigned>(network.state())
                  << ", remote node " << static_cast<unsigned>(node.node_id())
                  << " alive: " << (node.is_alive() ? "yes" : "no") << "\n";
    } catch (const canopen::Error &e) {
        std::cerr << "CanFestival error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
