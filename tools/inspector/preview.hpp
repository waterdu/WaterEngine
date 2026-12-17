#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include <memory>
#include <windows.h>

namespace inspector {
class Preview {
    struct Data;
    std::unique_ptr<Data> d;
public:
    Preview();
    ~Preview();
    void open(HWND panel, const std::filesystem::path& file);
    bool play(const std::string& clip);
    void toggle();
    bool playing() const;
    void orbit(float radians);
    void frame();
#ifdef INSPECTOR_LIGHTING_TEST
    std::vector<unsigned char> sampleFrame();
#endif
    bool seek(unsigned perMille);
    unsigned position() const;
    unsigned frames() const;
    const std::vector<std::string>& clips() const;
};
}