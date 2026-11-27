#include "ble_pocket_linux.h"
#include "light_bank.h"
#include <iostream>
#include <thread>

int main(int argc, char** argv)
{
    if (argc != 3 && argc != 4) return 2;
    try {
        pocket::PocketGatt device(argv[1], argv[2]);
        const auto identity = device.identity();
        const std::string name(identity.begin(), identity.end());
        if (name.rfind("SMC-PAD Pocket", 0) != 0) throw std::runtime_error("Unexpected device identity");
        const auto globals = device.read(4, 0, 12);
        if (globals[10] >= 4) throw std::runtime_error("Invalid Pocket preset");
        std::cout << "Pocket BLE identity and globals verified, preset " << int(globals[10]) + 1 << '\n';
        if (argc == 3) return 0;
        const std::string mode = argv[3];
        if (mode != "--test-rgb" && mode != "--test-bank") return 2;
        constexpr unsigned size = 0x2e24;
        for (unsigned offset = 0; offset < size; offset += 512)
            device.read(5, offset, std::min(512u, size - offset));
        if (mode == "--test-bank") {
            const auto bankAddress = globals[10] * 2931 + 2 * pocket::LightBankSize;
            const auto baseline = device.read(5, bankAddress, pocket::LightBankSize);
            pocket::PadRgb colors{};
            for (size_t pad = 0; pad < colors.size(); ++pad)
                colors[pad] = pad % 2 ? pocket::Rgb{12, 72, 102} : pocket::Rgb{86, 25, 99};
            const auto frame = pocket::rgbBank(baseline, colors);
            std::cout << "Bluetooth write payload " << device.writePayloadSize() << " bytes\n" << std::flush;
            try {
                const auto started = std::chrono::steady_clock::now();
                device.writeSettings(bankAddress, frame.data(), frame.size());
                const auto elapsed = std::chrono::steady_clock::now() - started;
                if (device.read(5, bankAddress, frame.size()) != frame)
                    throw std::runtime_error("RGB bank readback did not match");
                std::cout << "One 16-pad write acknowledged in "
                          << std::chrono::duration<float, std::milli>(elapsed).count()
                          << " ms and verified by readback\n" << std::flush;
                for (int tick = 0; tick < 8; ++tick) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                    device.read(4, 0, 12);
                }
            } catch (...) {
                if (device.read(5, bankAddress, baseline.size()) != baseline)
                    device.writeSettings(bankAddress, baseline.data(), baseline.size());
                throw;
            }
            device.writeSettings(bankAddress, baseline.data(), baseline.size());
            if (device.read(5, bankAddress, baseline.size()) != baseline)
                throw std::runtime_error("Original bank did not restore");
            std::cout << "Original bank restored byte for byte\n";
            return 0;
        }
        const auto address = globals[10] * 2931 + (2 * 16 + 12) * 26 + 5;
        const auto baseline = device.read(5, address, 3);
        const std::array<uint8_t,3> original{baseline[0], baseline[1], baseline[2]};
        const std::array<uint8_t,3> violet{90, 24, 134};
        try {
            device.rgb(address, violet);
            if (device.read(5, address, 3) != pocket::Bytes(violet.begin(), violet.end()))
                throw std::runtime_error("Violet readback did not match");
            std::cout << "PAD 13 bank 3 violet, confirmed by readback\n" << std::flush;
            for (int tick = 0; tick < 8; ++tick) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                device.read(4, 0, 12);
            }
        } catch (...) {
            device.rgb(address, original);
            throw;
        }
        device.rgb(address, original);
        if (device.read(5, address, 3) != baseline) throw std::runtime_error("Original RGB did not restore");
        std::cout << "Original PAD 13 RGB restored and verified\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
