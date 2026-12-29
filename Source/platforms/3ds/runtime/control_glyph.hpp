#pragma once
#include <cstdint>

namespace dusk::native::control {
enum class Key : std::uint8_t {
    None, A, B, X, Y, L, R, ZL, ZR, Start, Pad, Stick, CStick,
    Up, Right, Down, Left, Horizontal, Items, StickTilt,
};

// COutFont indices, not the numbers stored in BMG tags. 10–13 are plain arrows.
constexpr Key pictureKey(unsigned code) {
    constexpr Key buttons[] = {Key::A, Key::B, Key::CStick, Key::L, Key::R,
                               Key::X, Key::Y, Key::ZR, Key::Pad, Key::Stick};
    if (code < 10) return buttons[code];
    if (code >= 14 && code <= 19) return Key::Stick;
    switch (code) {
    case 23: return Key::A;
    case 49: return Key::Up;
    case 50: return Key::Items;
    case 65: return Key::Down;
    case 66: return Key::Horizontal;
    case 67: return Key::Right;
    case 68: return Key::Left;
    default: return Key::None;
    }
}

// Straight RGBA, transparent outside the cap. A small grid keeps the letters
// aligned to whole pixels even on the lower screen's nine-pixel buttons.
constexpr std::uint32_t pixel(Key key, int x, int y, int width, int height) {
    constexpr std::uint32_t rim = 0xe6eaf1ff, ink = 0x181c26ff, face = 0x303645ff;
    const int size = width < height ? width : height;
    const int dx = 2*x + 1 - width, dy = 2*y + 1 - height;
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    const int d = dx*dx + dy*dy, r = size*size;
    if (key == Key::None) return 0;
    if (key == Key::Stick || key == Key::StickTilt) {
        if (d > r) return 0;
        // The animated second frame leans left. J2D mirrors/turns the pair
        // for the other directions, just as it does for the adjacent arrows.
        const int u = key == Key::Stick ? dx : dx + size/4;
        const int cap = u*u + dy*dy;
        if (cap*100 < 38*r) return 0xb5bfcbff;
        if (cap*100 < 54*r) return rim;
        return d*100 > 77*r ? 0x818d9dff : ink;
    }
    if (key == Key::Pad || (key >= Key::Up && key <= Key::Items)) {
        const int arm = (size+1)/3;
        if ((ax > arm && ay > arm) || ax >= size || ay >= size) return 0;
        if (ax > arm || ay > arm) {
            const Key direction = ax > ay ? (dx < 0 ? Key::Left : Key::Right) : (dy < 0 ? Key::Up : Key::Down);
            if (key == direction || (key == Key::Horizontal && ax > ay) ||
                (key == Key::Items && direction != Key::Up)) return 0xff806eff;
        }
        const int edge = size > 15 ? size/7 : 2;
        return ax >= size-edge || ay >= size-edge || (ax > arm-edge && ay > arm-edge) ? rim : face;
    }
    const bool shoulder = key >= Key::L && key <= Key::Start;
    const bool pair = key == Key::ZL || key == Key::ZR;
    if (shoulder) {
        const int h = height < width*9/10 ? height : width*9/10;
        const int edge = (size+4)/7;
        if (ay > h || ax+ay > width+h-size/3) return 0;
        if (ax >= width-edge || ay >= h-edge || ax+ay > width+h-size/2) return rim;
    } else {
        if (d > r) return 0;
        if (d*100 > 76*r) return rim;
    }
    constexpr std::uint32_t accents[] = {0xff7777ff, 0xffdf5eff, 0x70bdffff, 0x7fe598ff};
    const bool nub = key == Key::CStick;
    const std::uint32_t letter = nub ? ink : key >= Key::A && key <= Key::Y ? accents[int(key)-1] : 0xffffffff;
    const bool start = key == Key::Start && width >= 21;
    const int margin = size >= 18 ? size/3 : width >= 13 ? 4 : 2;
    const int w = start ? width*4/5 : pair ? width-margin : size < 11 ? 3 : (size*4+4)/9;
    const int h = start && width <= height ? size/3 : shoulder ? size*5/9 : (size*3+2)/5;
    const int u = x - (width-w)/2, v = y - (height-h)/2;
    if (u >= 0 && u < w && v >= 0 && v < h) {
        // Five-bit rows: A B X Y L R S C. Wide shoulder combos use 3+1+3.
        constexpr unsigned rows[][7] = {
            {14,27,27,31,27,27,27}, {30,27,27,30,27,27,30},
            {27,27,14,4,14,27,27}, {27,27,27,14,4,4,4},
            {24,24,24,24,24,24,31}, {30,25,25,30,28,30,27},
            {15,24,24,14,3,3,30}, {15,24,24,24,24,24,15},
        };
        constexpr unsigned combo[][5] = {{116,20,36,68,119}, {118,21,38,69,117}};
        constexpr unsigned wide[][5] = {{0x1f4,0x024,0x044,0x084,0x1f7}, {0x1f6,0x025,0x046,0x085,0x1f5}};
        if (start) {
            // S T A R T, one blank column between the letters.
            constexpr unsigned bits[] = {0x77767, 0x42552, 0x72762, 0x12552, 0x72552};
            if (bits[v*5/h] & (1u << (18-u*19/w))) return letter;
        } else if (pair) {
            if (w >= 9) {
                if (wide[key == Key::ZR][v*5/h] & (256 >> ((2*u+1)*9/(2*w)))) return letter;
            } else if (combo[key == Key::ZR][v*5/h] & (64 >> (u*7/w))) return letter;
        } else {
            constexpr unsigned tiny[][5] = {
                {2,5,7,5,5}, {6,5,6,5,6}, {5,5,2,5,5}, {5,5,2,2,2},
                {4,4,4,4,7}, {6,5,6,5,5}, {7,4,7,1,7}, {7,4,4,4,7},
            };
            const int index = nub ? 7 : key == Key::Start ? 6 : int(key)-1;
            if (w < 5 || h < 7) {
                if (tiny[index][v*5/h] & (4 >> (u*3/w))) return letter;
            } else if (rows[index][(2*v+1)*7/(2*h)] & (16 >> ((2*u+1)*5/(2*w)))) return letter;
        }
    }
    return nub ? 0xb9c1cbff : dy < 0 ? face : ink;
}
} // namespace dusk::native::control
