#pragma once
#include "control_texture.hpp"
#include "JSystem/J2DGraph/J2DPicture.h"
#include "JSystem/J2DGraph/J2DScreen.h"
#include <string_view>

namespace dusk::native::control {
// A and B share a cap image, R can be a mirrored L, and the stick image
// doubles as a highlight. Match the actual leaves of each layout, not BTIs.
inline void adaptLayout(J2DScreen& screen, std::string_view name) {
    const auto put = [&](u64 tag, Key key = Key::None) {
        auto* pane = screen.search(tag);
        if (!pane || pane->getTypeID() != 18) return;
        auto* pic = static_cast<J2DPicture*>(pane);
        if (pic->getTextureCount() != 1 || !pic->getTexture(0)) return;
        // showNullPane unhides children after loading. Keep obsolete strokes,
        // lettering and glints transparent even then; they are animation anchors.
        pic->changeTexture(layoutTexture(key), 0);
        pic->setBlackWhite(0, 0xffffffff);
        if (key == Key::None) return;
        const auto white = [&](int i) { return JUtility::TColor(255, 255, 255, pic->corner(i).a); };
        pic->setCornerColor(white(0), white(1), white(2), white(3));
        if (key != Key::Pad) pic->setTexCoord(nullptr, BIND15, MIRROR0, false);
        if (pic->getRotateZ() != 0) pic->rotate(0);
    };
    const auto ab = [&] {
        put(MULTI_CHAR('a_btn'), Key::A); put(MULTI_CHAR('b_text_a')); put(MULTI_CHAR('a_btn_l'));
        put(MULTI_CHAR('b_btn'), Key::B); put(MULTI_CHAR('b_text_b')); put(MULTI_CHAR('b_btn_l'));
    };
    if (name == "zelda_game_image.blo") {
        ab();
        put(MULTI_CHAR('x_btn'), Key::X); put(MULTI_CHAR('b_text_x')); put(MULTI_CHAR('x_btn_l'));
        put(MULTI_CHAR('y_btn'), Key::Y); put(MULTI_CHAR('b_text_y')); put(MULTI_CHAR('y_btn_l'));
        put(MULTI_CHAR('zbtn'), Key::ZR); put(MULTI_CHAR('z_btn_t')); put(MULTI_CHAR('z_btnl'));
        for (u64 tag = MULTI_CHAR('juji_001'); tag <= MULTI_CHAR('juji_004'); ++tag) put(tag, Key::Pad);
    } else if (name == "zelda_game_image_button_info.blo" || name == "zelda_game_image_hakusha_a_btn.blo" ||
               name == "zelda_option_check.blo") {
        put(MULTI_CHAR('a_btn1'), Key::A); put(MULTI_CHAR('a_btn_t')); put(MULTI_CHAR('a_btn_l1'));
        if (name != "zelda_game_image_button_info.blo") return;
        put(MULTI_CHAR('b_btn'), Key::B); put(MULTI_CHAR('b_btn_t')); put(MULTI_CHAR('b_btn_l'));
        put(MULTI_CHAR('x_btn'), Key::X); put(MULTI_CHAR('x_btn_t')); put(MULTI_CHAR('x_btn_l'));
        put(MULTI_CHAR('y_btn'), Key::Y); put(MULTI_CHAR('y_btn_t')); put(MULTI_CHAR('y_btn_l'));
        put(MULTI_CHAR('r_btn_b'), Key::R); put(MULTI_CHAR('r_btn_r')); put(MULTI_CHAR('r_btn_l'));
        put(MULTI_CHAR('zbtn'), Key::ZR); put(MULTI_CHAR('z_btn_t')); put(MULTI_CHAR('z_btnl'));
        put(MULTI_CHAR('a_btn2'), Key::Start); put(MULTI_CHAR('a_btn_t1')); put(MULTI_CHAR('a_btn_l2'));
        put(MULTI_CHAR('c_btn'), Key::CStick);
        put(MULTI_CHAR('as_btn'), Key::Stick); put(MULTI_CHAR('as_btn1')); put(MULTI_CHAR('as_btn2'));
        put(MULTI_CHAR('as_btn4'), Key::Stick); put(MULTI_CHAR('as_btn3')); put(MULTI_CHAR('as_btn5'));
        put(MULTI_CHAR('b_btn1'), Key::B); put(MULTI_CHAR('b_btn_t1')); put(MULTI_CHAR('b_btn_l1'));
    } else if (name == "zelda_file_select.blo" || name == "zelda_file_select2.blo") {
        put(MULTI_CHAR('wabtn'), Key::A); put(MULTI_CHAR('wabtns')); put(MULTI_CHAR('abtn_t')); put(MULTI_CHAR('abtn_l'));
        put(MULTI_CHAR('wbbtn'), Key::B); put(MULTI_CHAR('bbtn_t')); put(MULTI_CHAR('bbtn_l'));
        put(MULTI_CHAR('w_a_bs')); put(name == "zelda_file_select.blo" ? MULTI_CHAR('wb_bs') : MULTI_CHAR('w_b_bs'));
    } else if (name == "zelda_collect_soubi_do_icon_parts.blo") {
        ab();
    } else if (name == "zelda_letter_select_base.blo") {
        put(MULTI_CHAR('g_lbtn'), Key::L); put(MULTI_CHAR('g_lbtn1')); put(MULTI_CHAR('g_lbtn2'));
        put(MULTI_CHAR('g_rbtn'), Key::R); put(MULTI_CHAR('g_btn_t'));
    } else if (name == "zelda_dungeon_map_spot_button.blo") {
        ab(); put(MULTI_CHAR('c_btn'), Key::CStick);
    } else if (name == "zelda_dungeon_map_base.blo") {
        put(MULTI_CHAR('c_btn2'), Key::Stick);
    } else if (name == "zelda_map_screen_title.blo") {
        put(MULTI_CHAR('a_btn'), Key::A); put(MULTI_CHAR('b_text_a')); put(MULTI_CHAR('a_btn_l'));
        put(MULTI_CHAR('b_btn1'), Key::B); put(MULTI_CHAR('b_text_b')); put(MULTI_CHAR('b_btn_l1'));
        put(MULTI_CHAR('zbtn'), Key::ZR); put(MULTI_CHAR('b_text_z')); put(MULTI_CHAR('z_btnl'));
        put(MULTI_CHAR('s_as_00'), Key::Stick);
        for (u64 tag = MULTI_CHAR('juji_005'); tag <= MULTI_CHAR('juji_008'); ++tag) put(tag, Key::Pad);
    } else if (name == "zelda_wolf_howl.blo") {
        put(MULTI_CHAR('cbtn'), Key::Stick);
        put(MULTI_CHAR('abtn'), Key::A); put(MULTI_CHAR('a_btn_t')); put(MULTI_CHAR('a_btn_l'));
    } else if (name == "zelda_option_base.blo") {
        put(MULTI_CHAR('g_zbtn'), Key::ZR); put(MULTI_CHAR('g_zbtn_t'));
    } else if (name == "SCRN/zelda_item_select_icon_message_ver2.blo") {
        put(MULTI_CHAR('gr_btn'), Key::R); put(MULTI_CHAR('gr_r_t')); put(MULTI_CHAR('gr_btn_l'));
        put(MULTI_CHAR('r_00'), Key::R); put(MULTI_CHAR('r_01')); put(MULTI_CHAR('r_btn_l'));
        put(MULTI_CHAR('l_btn'), Key::L); put(MULTI_CHAR('l_txt')); put(MULTI_CHAR('l_btn_l'));
        put(MULTI_CHAR('xbtn'), Key::X); put(MULTI_CHAR('xbtn_t')); put(MULTI_CHAR('xbtn_b')); put(MULTI_CHAR('x_btn_l'));
        put(MULTI_CHAR('ybtn'), Key::Y); put(MULTI_CHAR('ybtn_t')); put(MULTI_CHAR('ybtn_b')); put(MULTI_CHAR('y_btn_l'));
        put(MULTI_CHAR('cbtn'), Key::Stick); put(MULTI_CHAR('cbtn1')); put(MULTI_CHAR('cbtn2')); put(MULTI_CHAR('cbtn3'));
        put(MULTI_CHAR('cbtn6'), Key::Stick); put(MULTI_CHAR('cbtn4')); put(MULTI_CHAR('cbtn5')); put(MULTI_CHAR('cbtn7'));
    }
}
} // namespace dusk::native::control
