#!/usr/bin/env python3
"""Piezas de la interfaz del juego (image/ui/*.plist de los paquetes resources) -> ui/ui.fmp + ui/ui.idx.

Cada pieza sale de su atlas de cocos2d (con su tamaño original: sourceSize) a la mitad (el lienzo de 640 → la
PSP, como el resto de la interfaz) y va en su propia hoja de 8 bits con paleta (build_mapfx.write_pages).
ui.idx: una línea por hoja con el nombre (sin .png).

Uso: build_ui.py CARPETA_CPK SALIDA
"""
import io
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402
import plistsprites  # noqa: E402
from cpk import Cpk  # noqa: E402

PIECES = {
    ('Ver112_resources_pretutorial.cpk', 'image/ui/common/common3'): [
        'common_list_blue', 'common_list_blue_tap', 'common_base_square_bluedot', 'common_base_square_line',
        'common_sub_title_blue', 'common_sub_title_gray', 'common_sub_header', 'header_DecoFrame',
        'commonR_btnM_bg-blue-off', 'commonR_btnM_bg-blue-on', 'commonR_btnM_bg-navy-off', 'commonR_btnM_bg-navy-on',
        'common_select_corner_glow', 'common_tabNavi_bar-off', 'common_tabNavi_bar-on', 'common_frame_gdsquare_select',
        'common_base_round', 'commonR_btnBack_bg-off', 'commonR_btnBack_bg-on', 'common_base_grd',
        'common_list_square_shadow_blue', 'common_scroll_base', 'common_scroll_handle', 'common_label_new',
        'common_label_clear', 'common_arrow_select', 'common_btn_gdsquare_blue', 'common_btn_gdsquare_off'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/dailyquest/window'): [
        'window_base', 'window_corner_lb', 'window_corner_lt', 'window_corner_rb', 'window_corner_rt',
        'window_line_bottom', 'window_line_left', 'window_line_right', 'window_line_top'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/footer/footer'): [
        'footer_btn_home_off', 'footer_btn_home_on', 'footer_btn_unit_off', 'footer_btn_unit_on', 'footer_btn_item_off',
        'footer_btn_item_on', 'footer_btn_shop_off', 'footer_btn_shop_on', 'footer_btn_craft1', 'footer_btn_craft2',
        'footer_btn_gacha_off', 'footer_btn_gacha_on',
        'footer_btn_party1', 'footer_btn_party2', 'footer_btn_mission_off', 'footer_btn_mission_on', 'footer_bg',
        'mypage_footer_bg', 'footer_btn_bg'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/header/header'): [
        'header_bar_bkgradation', 'mypage_header_bg', 'mypage_header_line', 'emblem_default', 'mypage_header_',
        'mypage_icon_menu3', 'mypage_icon_menu4'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/home/mypage_ext3'): [
        'mypage_world1', 'mypage_world2', 'mypage_icon_mission1', 'mypage_icon_mission2', 'mypage_icon_pq1',
        'mypage_icon_pq2', 'mypage_icon_menu1', 'mypage_icon_menu2', 'mypage_palayerneme', 'mypage_icon_storydigest1',
        'mypage_icon_expedition1', 'mypage_icon_expedition2'],
    ('Ver202_resources.cpk', 'image/ui/expedition/Expedition'): [
        'Expd_rank_big_a', 'Expd_rank_big_b', 'Expd_rank_big_c', 'Expd_rank_big_d', 'Expd_rank_big_s',
        'Expedition_NewFrame_Normal', 'Expedition_NewFrame_Special', 'Expedition_NewFrame_tme',
        'Expedition_CurrFrame_Normal', 'Expedition_CurrFrame_Special', 'Expedition_CurrFrame_tme',
        'Expedition_progbar_fill', 'Expedition_progbar_frame', 'expd_clock', 'expd_gil', 'expd_success',
        'expd_greatsuccess', 'expd_amazingsuccess', 'expd_ExpeditionFail'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/home/mypage'): [
        'mypage_questreport', 'mypage_questreport2', 'mypage_info_bg'],
    ('Ver112_resources_pretutorial.cpk', 'image/ui/common/common_ext2'): ['icon_coin', 'icon_dia', 'middlebutton_label_buy',
                                                                         'middlebutton_label_yes', 'middlebutton_label_no',
                                                                         'arrow_large_l', 'arrow_large_r', 'num_slider_handle',
                                                                         'middlebutton_label_ok'],
    ('Ver112_resources_pretutorial.cpk', 'image/ui/common/common'): ['button_item1', 'button_item2', 'abilitybg',
                                                                    'abilitybg_gray', 'bottomline',
                                                                    'window_caption', 'list_frame1', 'button_middle1',
                                                                    'button_middle2', 'text_mp', 'button_middle_long1',
                                                                    'button_middle_long_red1', 'button_middle_long_red2',
                                                                    'button_middle_long2', 'num_slider_bg', 'quantity_bg',
                                                                    'num_slider_frame', 'num_slider_gauge'],
    ('Ver112_resources_pretutorial.cpk', 'image/ui/menu/menu'): ['menu_option_border', 'mail_icon_treasurebox'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/mission/mission'): ['mission_plate_list', 'mission_plate_list_clear',
                                                                    'mission_plate_title', 'mission_txt_bg'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/unit/unit2'): ['largebutton_square_icon_beast', 'largebutton_square_icon_powerup'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/unit/unit_ext3'): [
        'unit_equip_category_rhand', 'unit_equip_category_lhand', 'unit_equip_category_head', 'unit_equip_category_body',
        'unit_equip_category_accessory1', 'unit_equip_category_accessory2', 'unit_equip_category_bothhand',
        'unit_equip_category_materia1', 'unit_equip_category_materia2', 'unit_equip_category_materia3',
        'unit_equip_category_materia4', 'unit_status_label_hp', 'unit_status_label_mp', 'unit_status_label_attack',
        'unit_status_label_defense', 'unit_status_label_magic', 'unit_status_label_mind', 'unit_status_label_lv',
        'unit_resist_label_-', 'unit_resist_label_invalid', 'unit_raritystar', 'middlebutton_label_equip',
        'unit_status_button_smaill', 'unit_status_button_smaill_on', 'unit_magic_icon_white', 'unit_magic_icon_black',
        'unit_magic_icon_green', 'unit_magic_icon_blue', 'unit_magic_lv'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/unit/unit'): ['unit_namebg_chara', 'unit_statusframe',
                                                              'unit_status_button_bg', 'unit_skillbg'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/unit/unit3'): [
        'unit_status_button_small_label_chara', 'unit_status_button_small_label_magic',
        'unit_status_button_small_label_special', 'unit_status_button_small_label_category', 'unit_resistbg_s'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/unit/unit_ext2'): ['unit_resist_high', 'unit_resist_normal',
                                                                   'unit_resist_low', 'unit_statusbg', 'unit_equip_button1',
                                                                   'unit_equip_button2', 'unit_charastand_large',
                                                                   'unit_exp_gauge', 'unit_exp_bar', 'unit_partybg_top',
                                                                   'unit_partybg_bottom', 'unit_charastand_small'],
    ('Ver202_resources.cpk', 'image/ui/libra/libra'): ['libra_statusbg', 'libra_registbg', 'libra_close_btn1'],
    ('Ver202_resources.cpk', 'image/ui/subquest/subquest'): [
        'sq_questlist1', 'sq_questlist2', 'sq_quest_type1', 'sq_quest_type2', 'sq_check', 'sq_current', 'sq_complete',
        'sq_repo_title', 'sq_repo_window_center', 'sq_repo_window_line_top', 'sq_repo_window_line_bottom',
        'sq_repo_window_line_left', 'sq_repo_window_line_right', 'sq_repo_window_corner_lt', 'sq_repo_window_corner_rt',
        'sq_repo_window_corner_lb', 'sq_repo_window_corner_rb', 'sq_window_center', 'sq_window_line_top',
        'sq_window_line_bottom', 'sq_window_line_left', 'sq_window_line_right', 'sq_window_corner_lb',
        'sq_window_corner_rb', 'sq_window_corner_rt', 'sq_window_type', 'sq_npc_bg', 'sq_purpose_cap',
        'sq_purpose_list', 'sq_reward_cap', 'sq_reward_list'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/unit/equipment_icon'): [
        'equip_category_ssword', 'equip_category_msword', 'equip_category_lsword', 'equip_category_jsword',
        'equip_category_wand', 'equip_category_rod', 'equip_category_bow', 'equip_category_axe', 'equip_category_hammer',
        'equip_category_spear', 'equip_category_instrument', 'equip_category_whip', 'equip_category_throw',
        'equip_category_gun', 'equip_category_mace', 'equip_category_knucle', 'equip_category_lshield',
        'equip_category_hshield', 'equip_category_cap', 'equip_category_helmet', 'equip_category_clothes',
        'equip_category_larmor', 'equip_category_harmor', 'equip_category_robe', 'equip_category_accessory'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/item/item_frame'): [
        'item_frame_0', 'item_frame_1', 'item_frame_2', 'item_frame_3', 'item_frame_4', 'item_frame_5', 'item_frame_6'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/create/create'): ['cre_recipe_bg'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/beast/summon_ext3'): ['summon_frame', 'summon_star_big',
                                                                      'summon_star_mini', 'uniticon_frame',
                                                                      'summon_status', 'summoning_bg', 'summon_lv',
                                                                      'summon_name'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/beast/summon'): ['sumboard_bg'],
    ('Ver202_resources.cpk', 'image/ui/dailylogin/dailylogin'): ['daily_login_backing_text', 'daily_login_badge_yellow',
        'daily_login_balloon', 'daily_login_banner_dailylogin_00', 'daily_login_button_middle_long1',
        'daily_login_button_middle_long2', 'daily_login_glow', 'daily_login_icon_lapis', 'daily_login_item_frame_off_small',
        'daily_login_item_frame_on', 'daily_login_item_frame_on_small', 'daily_login_kupo', 'daily_login_number0',
        'daily_login_number1', 'daily_login_number2', 'daily_login_number3', 'daily_login_number4', 'daily_login_number5',
        'daily_login_number6', 'daily_login_number7', 'daily_login_number8', 'daily_login_number9', 'label_claimed'],
    ('Ver202_resources.cpk', 'image/ui/panelquest/panelquest'): ['pq_panel_red_off', 'pq_panel_red_on',
        'pq_panel_claimed_quest', 'pq_panel_header', 'pq_panel_complete', 'pq_panel_separator', 'pq_panel_separator_vert',
        'pq_panel_yellow_off', 'pq_panel_yellow_on', 'pq_panel_purple_off', 'pq_panel_purple_on', 'pq_panel_claimed_reward',
        'pq_panel_complete_all', 'pq_panel_locked_screen', 'pq_reward_separator_vert', 'panelquest_moogle',
        'panelquest_balloon'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/beast/summon_ext2'): ['summon_status_bgcol'],
    ('Ver162_resources_tutorial.cpk', 'image/ui/quest/quest_ext3'): ['result_txt_gil', 'result_txt_unitexp',
                                                                     'result_txt_exp', 'result_rankup_info', 'quest_comp_infoplate',
        'quest_dotroad_red', 'quest_new', 'quest_complete', 'quest_clear', 'quest_missionstar_mini',
        'quest_missionstar_mini_frame', 'quest_missionplate', 'quest_missionplate_clear', 'quest_missionstar',
        'quest_missionstar_frame', 'quest_missionstar_silver', 'quest_mission_cleared', 'quest_mission_achieving',
        'quest_tab_mission_2', 'quest_arealine', 'quest_mission_complete', 'quest_wave', 'quest_nocontinue', 'quest_plate2', 'region_plate2'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/quest/quest_ext2'): ['result_name_bg', 'result_subtitle', 'quest_mission_numplate',
                                                                            'result_bg', 'result_bg_top', 'result_bg_bottom',
                                                                            'result_exp_bg', 'result_exp_gauge',
                                                                            'result_exp_bar', 'result_unit',
        'dungeon_plate1', 'town_plate1', 'conti_plate1', 'region_plate1'],
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/quest/quest'): ['quest_plate1', 'quest_plate_field', 'unit_plate_l1',
                                                                       'quest_plate_summon'],
    ('Ver162_resources_tutorial.cpk', 'image/battle/battle'): ['battle_result', 'battle_result_bg', 'battle_result_line',
        'battle_unit_active', 'battle_unit_wait', 'battle_unit_off', 'battle_unit_hp_gauge', 'battle_unit_hp_bar1',
        'battle_unit_hp_bar2', 'battle_unit_hp_bar3', 'battle_unit_hp_damage', 'battle_unit_mp_gauge', 'battle_unit_mp_bar',
        'battle_unit_limit_gauge', 'battle_unit_limit_gauge_full', 'battle_unit_limit_bar', 'battle_unit_limit_bar_full',
        'battle_bg_ally', 'battle_bg_enemy', 'battle_bg_info', 'battle_header_enemystatus', 'battle_header_unitstatus',
        'battle_talk_window', 'battle_enemy_hp_gauge', 'battle_enemy_hp_bar1', 'battle_enemy_hp_bar2', 'battle_enemy_hp_bar3',
        'battle_enemy_break_bar', 'battle_summon_gauge', 'battle_summon_gaugebg', 'battle_summon_bar', 'battle_gaugebg',
        'battle_com_bg', 'battle_skill_ally', 'battle_skill_enemy', 'battle_bg_unit_icon'],
    ('Ver162_resources_tutorial.cpk', 'image/battle/battle_ext2'): [
        'battle_unit_barrier_gauge', 'battle_unit_barrier_bar', 'battle_title_base_dotblue', 'battle_talk_cursor',
        'battle_flick_bg', 'battle_com_icon_attack', 'battle_com_icon_magic', 'battle_com_icon_item', 'battle_com_icon_limit',
        'battle_com_icon_summon', 'battle_com_icon_special', 'battle_com_icon_defense', 'battle_base_partyunit'],
    # premio por días entrados en total (TotalLoginBonusScene, layout/loginbonus/layout_total_login_bonus.csv)
    ('Ver202_resources.cpk', 'image/ui/loginbonus/loginbonus'): [
        'lgb_title_total', 'lgb_txtbg', 'lgb_itembg_total', 'lgb_itemframe_total', 'lgb_itemframe', 'lgb_moogle',
        'lgb_balloon', 'lgb_tapscreen'],
    ('Ver202_resources.cpk', 'image/ui/shop/shop'): ['expt_achieved'],
}

# Imágenes sueltas enteras (no atlas): (paquete, ruta, nombre)
LOOSE = [
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/unit/unit_partybg_summon.png', 'unit_partybg_summon'),
    # fondo y marco de la Vision Card (VisionCardUI, tamaño «s» = el de su animación); native/common_lang/sd/visioncard
    ('Ver20_visioncard2_common.cpk', 'vc_bg_01_s.png', 'vc_bg_01_s'),
    ('Ver273_resources_common.cpk', 'image/ui/loginbonus/lgb_bg_total.png', 'lgb_bg_total'),
    ('Ver20_visioncard2_common.cpk', 'vc_frame_01_s.png', 'vc_frame_01_s'),
]

# Imágenes sueltas en rejilla (no atlas): (paquete, ruta, ancho y alto de la celda, celdas, prefijo) → prefijo_N
GRIDS = [
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/unit/attribute_icon_40.png', 40, 40, 8, 'attribute_icon'),
    ('Ver172_resources_common_tutorial.cpk', 'image/ui/unit/badstatus_icon_40.png', 40, 40, 8, 'badstatus_icon'),
]


def main(cpkdir, out):
    cpkdir, out = Path(cpkdir), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    pages, names = [], []
    for (pack, base), wanted in PIECES.items():
        c = Cpk(cpkdir / pack)
        ents = {e.path: e for e in c.entries}
        fr = plistsprites.frames(c.read(ents[base + '.plist']).decode())
        atlas = Image.open(io.BytesIO(c.read(ents[base + '.png']))).convert('RGBA')
        for n in wanted:
            im = plistsprites.sprite(atlas, fr[n + '.png'])
            im = im.resize((max(1, round(im.width / 2)), max(1, round(im.height / 2))), Image.LANCZOS)
            pages.append(im)
            names.append(n)
    for pack, path, name in LOOSE:
        c = Cpk(cpkdir / pack)
        ents = {e.path: e for e in c.entries}
        im = Image.open(io.BytesIO(c.read(ents[path]))).convert('RGBA')
        pages.append(im.resize((max(1, round(im.width / 2)), max(1, round(im.height / 2))), Image.LANCZOS))
        names.append(name)
    for pack, path, cw, ch, count, prefix in GRIDS:
        c = Cpk(cpkdir / pack)
        ents = {e.path: e for e in c.entries}
        sheet = Image.open(io.BytesIO(c.read(ents[path]))).convert('RGBA')
        for i in range(count):
            im = sheet.crop((i * cw, 0, i * cw + cw, ch))
            pages.append(im.resize((cw // 2, ch // 2), Image.LANCZOS))
            names.append('%s_%d' % (prefix, i))
    build_mapfx.write_pages(pages, out / 'ui.fmp')
    (out / 'ui.idx').write_text('\n'.join(names) + '\n')
    print(len(pages), 'piezas', (out / 'ui.fmp').stat().st_size, 'B')
    return pages, names


if __name__ == '__main__':
    pages, names = main(*sys.argv[1:3])
    if len(sys.argv) > 3:   # hoja de muestra
        sheet = Image.new('RGBA', (1200, 1400), (70, 70, 70, 255))
        x = y = rowh = 0
        from PIL import ImageDraw
        d = ImageDraw.Draw(sheet)
        for im, n in zip(pages, names):
            if x + im.width > 1200:
                x, y, rowh = 0, y + rowh + 14, 0
            sheet.alpha_composite(im, (x, y + 12))
            d.text((x, y), n[:22], fill=(255, 255, 0, 255))
            x += max(im.width, 120) + 6
            rowh = max(rowh, im.height)
        sheet.save(sys.argv[3])
