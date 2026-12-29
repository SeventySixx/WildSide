// Writes one sequence of a sound file to a WAV file, to listen to it outside the game.
//   wildside_sound <sound.wsa> <sequence> <seconds> <out.wav>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "audio/driver.hpp"

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "usage: wildside_sound <sound.wsa> <sequence> <seconds> <out.wav>\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> file{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ws::SoundBank bank;
    std::string error;
    if (!ws::load_sound_bank(file.data(), file.size(), bank, error)) {
        std::fprintf(stderr, "%s: %s\n", argv[1], error.c_str());
        return 1;
    }
    const long sequence = std::strtol(argv[2], nullptr, 0), seconds = std::strtol(argv[3], nullptr, 0);
    if (sequence < 0 || sequence > 255 || seconds < 1 || seconds > 600) return 2;

    ws::SoundDriver driver(bank);
    driver.start(static_cast<uint8_t>(sequence));
    std::vector<int16_t> samples(static_cast<size_t>(seconds) * ws::Chips::kRate * 2);
    driver.render(samples.data(), samples.size() / 2);

    std::ofstream out(argv[4], std::ios::binary);
    const auto put = [&](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out.put(static_cast<char>(v >> (8 * i)));
    };
    const uint32_t size = static_cast<uint32_t>(samples.size() * 2);
    out << "RIFF";
    put(36 + size, 4);
    out << "WAVEfmt ";
    put(16, 4);
    put(1, 2);  // PCM
    put(2, 2);  // stereo
    put(ws::Chips::kRate, 4);
    put(ws::Chips::kRate * 4, 4);
    put(4, 2);
    put(16, 2);
    out << "data";
    put(size, 4);
    for (const int16_t s : samples) put(static_cast<uint16_t>(s), 2);
    return out ? 0 : 1;
}
