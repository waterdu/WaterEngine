#include "waterengine/input_frame.hpp"
#include <stdexcept>

using namespace waterengine::input;
int main() {
    constexpr uint16_t mask=0x1ff;
    for (unsigned old=0;old<=mask;++old) {
        for (unsigned held=0;held<=mask;++held) {
            Frame raw{1,-1,uint16_t(held),5,5};
            const auto frame=normalize(uint16_t(old),raw,mask);
            if (!valid_transition(uint16_t(old),frame,mask) ||
                frame.held!=held || (frame.pressed ^ frame.released)!=(old ^ held) ||
                predict(frame)!=Frame{1,-1,uint16_t(held),0,0})
                throw std::runtime_error("edge or prediction mismatch");
        }
    }
    ButtonLatch keys;
    keys.update(1,true);
    keys.update(1,false);
    keys.update(8,true);
    if (keys.consume(0,0)!=Frame{0,0,8,9,1} || keys.consume(0,0)!=Frame{0,0,8,0,0})
        throw std::runtime_error("short tap or repeat");
    if (valid_sample({-128},mask) || valid_sample({0,0,512},mask) ||
        valid_transition(0,{0,0,1},mask))
        throw std::runtime_error("invalid input accepted");
}
