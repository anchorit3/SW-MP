#!/usr/bin/env perl
use strict;
use warnings;

my (@sections, %known);

sub widget {
    my ($name, $class, $props, @children) = @_;
    return $name if $known{$name}++;
    my @lines = ("[$name]", "class=$class");
    push @lines, map { s/^\s+|\s+$//gr } grep { /\S/ } split /;/, $props;
    if (@children) {
        push @lines, "child=" . scalar(@children);
        push @lines, map { "object" . ($_ + 1) . "=$children[$_]" } 0 .. $#children;
    }
    push @sections, join("\n", @lines) . "\n";
    return $name;
}

sub panel  { my ($n, $p, @c) = @_; return widget($n, "GUIPanel", $p, @c); }
sub text   { my ($n, $p) = @_; return widget($n, "GUIText", "caption=...;fontsize=10;$p"); }
sub button { my ($n, $p) = @_; return widget($n, "GUIButton", "fontsize=10;$p"); }
sub box    { my ($l, $t, $w, $h) = @_; return "left=$l;top=$t;width=$w;height=$h"; }

my $std   = "fontname=int01;fontcolor=IntStd";
my $head  = "fontname=int00;fontcolor=IntStd";
my $right = "aligment=ALH_RIGHT ALV_TOP";
my $mid   = "aligment=ALH_CENTER ALV_TOP";
my $rel   = "align=ALX_RELATIVE ALY_RELATIVE";

sub skin {
    my ($texture, $hot, $color) = @_;
    $hot   //= $texture;
    $color //= "ButtonNormal";
    return "texture=$texture;color=$color;hilight_texture=$hot;hilight_color=White;" .
           "down_texture=$hot;down_color=White;gray_texture=$texture;gray_color=ButtonDisabled";
}

sub icon_button {
    my ($name, $l, $t, $texture) = @_;
    return button($name, box($l, $t, 34, 34) . ";" . skin($texture));
}

sub big_button {
    my ($name, $l, $t, $texture, $w) = @_;
    $texture //= "WinButton";
    $w       //= 150;
    return button($name, box($l, $t, $w, 40) . ";aligment=ALH_CENTER ALV_CENTER;caption=...;fontname=int00;" .
        "fontcolor=IntBlue;hilight_fcolor=IntStd;down_fcolor=IntStd;gray_fcolor=TextButDisabled;" . skin($texture, "${texture}H"));
}

sub lit_button {
    my ($name, $l, $t) = @_;
    return button($name, box($l, $t, 150, 40) . ";enabled=0;aligment=ALH_CENTER ALV_CENTER;caption=...;fontname=int00;" .
        "fontcolor=IntStd;gray_fcolor=IntStd;texture=WinButtonH;gray_texture=WinButtonH;color=White;gray_color=White");
}

sub page_tab {
    my ($name, $l, $w, $texture, $lit, $fixed) = @_;
    my ($dx, $color, $font) = ($texture eq "levelup_tab" ? 10 : -5, $lit ? "IntFonAct" : "IntFonPas", $lit ? "White" : "IntBlue");
    return button($name, box($l, -9, $w, 25) . ";stretch=1;aligment=ALH_CENTER ALV_CENTER;caption=...;fontname=int00;" .
        "fontcolor=$font;gray_fcolor=$font;hilight_fcolor=White;down_fcolor=White;textdx=$dx;textdy=2;" .
        "texture=$texture;color=$color;gray_texture=$texture;gray_color=$color;hilight_texture=$texture;" .
        "hilight_color=IntFonAct;down_texture=$texture;down_color=IntFonAct" . ($lit || $fixed ? ";enabled=0" : ""));
}

sub title_tab { my ($name, $l, $w) = @_; return page_tab($name, $l, $w, "levelup_tab_inv", 0, 1); }
sub sub_tab {
    my ($name, $l, $w) = @_;
    return (page_tab($name, $l, $w, "levelup_tab", 0), page_tab("${name}On", $l, $w, "levelup_tab", 1));
}

sub header {
    my ($name, $l, $t, $w) = @_;
    return panel($name, box($l, $t, $w, 15) . ";texture=lineframe;stretch=1",
        text("${name}Text", box(0, -8, $w, 20) . ";$right;textdx=-15;fontname=int00;fontcolor=IntGreen"));
}

sub divider {
    my ($name, $l, $t, $w) = @_;
    my $half = int($w / 2);
    return panel($name, box($l, $t, $w, 5),
        panel("${name}L", box(0, 0, $half, 5) . ";texture=DesignLineLeft;stretch=1"),
        panel("${name}R", box($half, 0, $half, 5) . ";texture=DesignLineRight;stretch=1"));
}

sub edit {
    my ($suffix, $l, $t, $w, $max, $mask) = @_;
    return panel("pPanel$suffix", box($l, $t, $w, 25) . ";texture=edit_image;stretch=1",
        widget("pEdit$suffix", "GUIEdit",
            "left=10;top=2;MaxLength=$max;InputMask=$mask;InvertMask=TRUE;fontsize=10;textdy=3;$std"));
}

sub hot_frame { return "stretch=1;hilight_texture=white_ramka;hilight_color=IntStd;down_texture=white_ramka;down_color=White"; }

sub item_tile {
    my ($name, $l, $t) = @_;
    return panel($name, box($l, $t, 82, 82),
        panel("pTileFon",   box(0, 0, 82, 82) . ";texture=inventory_item_fon;color=IntFon"),
        panel("pTileSel",   box(1, 1, 80, 80) . ";texture=white_fon;stretch=1"),
        panel("pTileImage", box(1, 1, 80, 80) . ";stretch=1"),
        panel("pTileFrame", box(0, 0, 82, 82) . ";texture=FrameVoid;transparent=1"),
        text("pTilePrice",  box(0, 4, 78, 20) . ";$right;fontname=int01b;fontcolor=IntStd"),
        text("pTileCount",  box(0, 62, 76, 18) . ";$right;fontname=int01b;fontcolor=IntStd"),
        button("pTileButton", box(0, 0, 82, 82) . ";" . hot_frame()));
}

sub pilot_tile {
    my ($name, $l, $t) = @_;
    return panel($name, box($l, $t, 68, 106),
        panel("pPilotFon",   box(0, 0, 64, 15) . ";texture=pilot_item_fon;color=IntFon"),
        panel("pPilotSel",   box(1, 1, 64, 15) . ";texture=white_fon;stretch=1"),
        panel("pPilotImage", box(1, 17, 64, 64) . ";stretch=1"),
        panel("pPilotFrame", box(0, 0, 68, 84) . ";texture=FrameTeam;color=IntBlue;transparent=1"),
        text("pPilotName",   box(0, 3, 66, 14) . ";$mid;fontname=int02;fontcolor=IntStd"),
        panel("pPilotCostBox", box(0, 85, 66, 20) . ";texture=edit_image;stretch=1;color=IntBlue"),
        text("pPilotCost",   box(0, 86, 66, 18) . ";$mid;$std"),
        button("pPilotButton", box(0, 0, 66, 83) . ";" . hot_frame()));
}

sub mini_pilot {
    my ($name, $l, $t) = @_;
    return panel($name, box($l, $t, 34, 34) . ";texture=white_ramka;stretch=1;color=IntBlue",
        panel("pMiniImage", box(1, 1, 32, 32) . ";stretch=1"));
}

sub hangar_tile {
    my ($name, $l, $t) = @_;
    return panel($name, box($l, $t, 101, 68),
        panel("pHangarFon",   box(1, 1, 64, 64) . ";texture=hangar_item_fon;color=IntFon"),
        panel("pHangarSel",   box(1, 1, 64, 64) . ";texture=white_fon;stretch=1"),
        panel("pHangarShip",  box(1, 1, 64, 64) . ";stretch=1"),
        panel("pHangarPilot", box(66, 33, 32, 32) . ";stretch=1"),
        panel("pHangarFrame", box(0, 0, 101, 68) . ";texture=hangar_item_ramka;color=IntBlue;transparent=1"),
        text("pHangarNumber", "left=76;top=10;fontname=int01;fontcolor=IntBlue"),
        button("pHangarButton", box(0, 0, 100, 66) . ";" . hot_frame()));
}

sub slot_tile {
    my ($name) = @_;
    return panel($name, box(0, 0, 82, 82),
        "pTileFon", "pTileSel", "pTileImage", "pTileFrame", "pTilePrice", "pTileCount", "pTileButton");
}

sub arrows {
    my ($name, $l, $r, $t) = @_;
    return (button("${name}Left", box($l, $t, 30, 80) . ";" . skin("inventory_left_button")),
            button("${name}Right", box($r, $t, 30, 80) . ";" . skin("inventory_right_button")));
}

sub small_arrows {
    my ($name, $l, $r, $t) = @_;
    return (button("${name}Left", box($l, $t, 24, 16) . ";" . skin("ArrowLeft")),
            button("${name}Right", box($r, $t, 24, 16) . ";" . skin("ArrowRight")));
}

sub ship_sheet {
    my ($name, $l, $t, $wide) = @_;
    my $p = $name;
    my ($title, $names2, $values1, $values2) = $wide ? (490, 270, 255, 500) : (340, 190, 180, 365);
    my @head = (
        text("${p}Title", box(15, $wide ? 20 : 35, $title, 20) . ";$mid;$head"),
        text("${p}Names1", "left=15;top=" . ($wide ? 50 : 75) . ";$std"),
        text("${p}Values1", box($values1 - 90, $wide ? 50 : 75, 90, 60) . ";$right;$std"),
        text("${p}Names2", "left=$names2;top=" . ($wide ? 50 : 75) . ";$std"),
        text("${p}Values2", box($values2 - 90, $wide ? 50 : 75, 90, 60) . ";$right;$std"));
    push @head, text("${p}About", box(15, 170, 490, 60) . ";word_wrap=1;$std") unless $wide;
    push @head, panel("${p}Picture", box(375, 35, 130, 130) . ";texture=white_ramka;stretch=1;color=IntStd",
        panel("${p}PictureFon", box(1, 1, 128, 128) . ";texture=hangar_item_fon;color=IntFon;stretch=1"),
        panel("${p}PictureImage", box(1, 1, 128, 128) . ";stretch=1"),
        small_arrows("${p}Skin", 1, 105, 113)) unless $wide;
    my @slots = map { slot_tile("${p}Slot$_") } 0 .. 8;
    my @labels = map { (text("${p}SlotName$_", box(0, 0, 160, 20) . ";fontname=int01b;fontcolor=IntStd"),
                        text("${p}SlotKind$_", box(0, 0, 160, 20) . ";fontname=int01b;fontcolor=IntStd")) } 0 .. 8;
    return panel($name, box($l, $t, 520, 580), @head,
        panel("${p}Gear", box(4, $wide ? 125 : 215, 512, 340),
            panel("${p}Schematic", box(0, 0, 512, 340)), @labels, @slots));
}

my $lobby = panel("pPageLobby", box(0, 0, 800, 600),
    panel("pLobbyPanel", box(100, 50, 600, 500) . ";texture=info_fon;stretch=1",
        panel("pTitleLeft", "left=80;top=35;texture=DesignTitleLeft"),
        panel("pTitleRight", "left=280;top=15;texture=DesignTitleRight"),
        text("pLobbyTitle", "left=0;top=30;align=ALH_CENTER;aligment=ALH_CENTER;$head"),
        header("pYouHeader", 30, 86, 550),
        text("pYouState", box(40, 78, 300, 20) . ";fontname=int01;fontcolor=IntStd"),
        (map { pilot_tile("pYouPilot$_", 43 + 90 * $_, 110) } 0 .. 5),
        header("pPartnerHeader", 30, 238, 550),
        text("pPartnerState", box(40, 230, 300, 20) . ";fontname=int01;fontcolor=IntStd"),
        panel("pPartnerTeam", box(0, 262, 600, 238),
            (map { pilot_tile("pPartnerPilot$_", 43 + 90 * $_, 0) } 0 .. 5),
            header("pMoneyHeader", 30, 124, 260),
            text("pMoneyNames", box(40, 142, 120, 80) . ";$std"),
            text("pMoneyValues", box(110, 142, 175, 80) . ";$right;$std"),
            header("pRecentChatHeader", 310, 124, 270),
            (map { text("pRecentChat$_", box(318, 142 + 18 * $_, 262, 18) . ";$std") } 0 .. 2),
            edit("LobbyChat", 312, 198, 266, 60, "|")),
        panel("pConnect", box(0, 262, 600, 170),
            text("pLblName", "left=60;top=4;$std"), edit("Name", 230, 0, 290, 20, "\\/:*?\"<>|"),
            text("pLblIp", "left=60;top=38;$std"), edit("Ip", 230, 34, 290, 39, "\\/:*?\"<>|"),
            text("pLblPort", "left=60;top=72;$std"), edit("Port", 230, 68, 100, 5, "\\/:*?\"<>|"),
            big_button("pHost", 135, 108), big_button("pJoin", 315, 108)),
        panel("pWaiting", box(0, 262, 600, 200),
            text("pWaitingText", box(40, 10, 520, 125) . ";$mid;$head"), big_button("pCancel", 225, 150)),
        text("pNextStep", box(20, 56, 560, 20) . ";$mid;fontname=int01;fontcolor=Yellow")));

my $team = panel("pPageTeam", box(0, 0, 800, 600),
    panel("pTeamLeft", box(0, 10, 270, 580) . ";texture=left_panel_first;stretch=1;transparent=1",
        title_tab("pTeamCaption", 40, 135),
        (map { pilot_tile("pTeamPilot$_", 20 + 80 * ($_ % 3), 35 + 110 * int($_ / 3)) } 0 .. 5),
        pilot_tile("pTeamPilot6", 20, 255),
        text("pCommanderText", box(100, 255, 160, 80) . ";word_wrap=1;$std"),
        text("pPaintTitle", box(100, 332, 160, 18) . ";$mid;fontname=int01;fontcolor=IntGreen"),
        small_arrows("pPaint", 100, 236, 353),
        text("pPaintName", box(124, 350, 112, 20) . ";$mid;$std"),
        header("pAboutHeader", 5, 385, 255),
        text("pAboutText", box(20, 405, 235, 160) . ";word_wrap=1;$std")),
    panel("pTeamRight", box(280, 10, 520, 580) . ";texture=right_panel_first;stretch=1;transparent=1",
        ship_sheet("pTeamSheet", 0, 0, 0),
        panel("pRoster", box(0, 0, 520, 580),
            text("pRosterTitle", box(0, 35, 520, 20) . ";$mid;$head"),
            (map { pilot_tile("pRosterPilot$_", 22 + 80 * ($_ % 6), 75 + 115 * int($_ / 6)) } 0 .. 17),
            divider("pRosterLine", 60, 440, 400),
            big_button("pLook", 100, 470), big_button("pToggleUnit", 270, 470)),
        sub_tab("pTabTeamShip", 225, 115), sub_tab("pTabPilots", 355, 115)));

my $base = panel("pPageBase", box(0, 0, 800, 600),
    panel("pBaseLeft", box(0, 20, 270, 455) . ";texture=left_panel_first;stretch=1;transparent=1",
        title_tab("pHangarCaption", 40, 135),
        panel("pMothership", box(20, 35, 130, 130),
            panel("pMothershipFon", box(1, 1, 128, 128) . ";texture=hangar_item_fon;stretch=1;color=IntFon"),
            panel("pMothershipSel", box(1, 1, 128, 128) . ";texture=white_fon;stretch=1"),
            panel("pMothershipImage", box(1, 1, 128, 128) . ";stretch=1"),
            panel("pMothershipFrame", box(0, 0, 130, 130) . ";texture=white_ramka;color=IntBlue;stretch=1;transparent=1"),
            button("pMothershipButton", box(0, 0, 130, 112) . ";" . hot_frame()),
            small_arrows("pBaseSkin", 1, 105, 113)),
        (map { mini_pilot("pMini$_", 167 + 48 * ($_ % 2), 35 + 48 * int($_ / 2)) } 0 .. 5),
        (map { hangar_tile("pHangar$_", 20 + 130 * ($_ % 2), 180 + 70 * int($_ / 2)) } 0 .. 5),
        header("pAccountHeader", 10, 400, 250),
        panel("pAccountSign", box(12, 420, 16, 16) . ";texture=SignCredits;color=IntStd"),
        text("pAccount", "left=32;top=421;$std"),
        icon_button("pAutoEquip", 140, 415, "ButMaxCounts"),
        icon_button("pStrip", 178, 415, "ButClearHangar"),
        icon_button("pStarter", 216, 415, "ButSetDefault")),
    panel("pBaseRight", box(280, 20, 520, 455),
        panel("pSheetFrame", box(0, 0, 520, 455) . ";texture=right_panel_first;stretch=1;transparent=1"),
        panel("pShopFrame", box(0, 16, 520, 285) . ";texture=right_panel_shop_inv;stretch=1",
            panel("pInfoFrame", box(0, 285, 520, 154) . ";texture=right_panel_shop;stretch=1;transparent=1")),
        ship_sheet("pBaseSheet", 0, 0, 1),
        panel("pShop", box(0, 0, 520, 455),
            (map { item_tile("pShopItem$_", 45 + 88 * ($_ % 5), 30 + 88 * int($_ / 5)) } 0 .. 14),
            arrows("pShopPage", 11, 482, 119),
            panel("pInfo", box(0, 301, 520, 154),
                slot_tile("pInfoTile"),
                icon_button("pBuy", 34, 104, "ButBuy"), icon_button("pSell", 34, 104, "ButSell"),
                text("pInfoTitle", box(100, 8, 410, 20) . ";$mid;$head"),
                text("pInfoText", box(100, 34, 405, 112) . ";word_wrap=1;$std"),
                text("pInfoNames", "left=100;top=38;$std"),
                text("pInfoValues", box(200, 38, 90, 110) . ";$right;$std"),
                text("pInfoSlots", "left=320;top=38;$std"))),
        sub_tab("pTabShop", 205, 135), sub_tab("pTabShip", 345, 135)),
    panel("pStrip2", box(0, 480, 800, 120) . ";texture=inventory_panel;stretch=1",
        arrows("pGearPage", 10, 760, 35),
        (map { my ($i, $color) = @$_;
               my $texture = $i ? "inventory_tab" : "inventory_tab_first";
               my $props = box(50 + 115 * $i, 0, 115, 25) . ";aligment=ALH_CENTER ALV_CENTER;caption=...;fontname=int01;textdy=2;" .
                   "fontcolor=$color;gray_fcolor=$color;hilight_fcolor=White;down_fcolor=White;texture=$texture;gray_texture=$texture;" .
                   "hilight_texture=$texture;hilight_color=IntFonAct;down_texture=$texture;down_color=IntFonAct";
               (button("pFilter$i", "$props;color=IntFonPas;gray_color=IntFonPas"),
                button("pFilter${i}On", "$props;color=IntFonAct;gray_color=IntFonAct;enabled=0")) }
            [0, "IntBlue"], [1, "White"], [2, "Yellow"], [3, "IntGreen"], [4, "IntBlue"]),
        text("pNotice", box(630, 4, 160, 20) . ";$mid;fontname=int01;fontcolor=Yellow"),
        (map { item_tile("pGear$_", 51 + 88 * $_, 32) } 0 .. 7)),
    slot_tile("pDragTile"));

sub mission_card {
    my ($i, $t) = @_;
    return panel("pMission$i", box(15, $t, 360, 116),
        panel("pMissionSel", box(0, 0, 355, 108) . ";texture=white_ramka;stretch=1;color=IntStd"),
        text("pMissionTitle", box(10, 8, 250, 22) . ";fontname=int00;fontcolor=IntGreen"),
        panel("pMissionFrame", box(274, 8, 72, 72) . ";texture=white_ramka;stretch=1;color=IntBlue",
            panel("pMissionImage", box(1, 1, 70, 70) . ";stretch=1")),
        text("pMissionText", box(10, 32, 250, 72) . ";word_wrap=1;$std"),
        text("pMissionMark", box(262, 84, 92, 20) . ";$mid;fontname=int01;fontcolor=IntGreen"),
        button("pMissionButton", box(0, 0, 355, 108) . ";" . hot_frame()),
        divider("pMissionLine", 2, 112, 350));
}

my $news = panel("pPageNews", box(0, 0, 800, 600),
    panel("pNewsLeft", box(0, 20, 395, 575) . ";texture=left_panel_first;stretch=1;transparent=1",
        title_tab("pNewsCaption", 40, 135),
        (map { text("pChatLine$_", box(25, 40 + 24 * $_, 350, 20) . ";$std") } 0 .. 18),
        edit("Chat", 20, 515, 355, 38, "|")),
    panel("pNewsRight", box(405, 20, 395, 575) . ";texture=right_panel_first;stretch=1;transparent=1",
        title_tab("pMissionCaption", 220, 135),
        mission_card(0, 32), mission_card(1, 152), mission_card(2, 272),
        text("pBudgetTitle", box(25, 396, 345, 20) . ";fontname=int00;fontcolor=IntGreen"),
        text("pBudgetText", box(25, 420, 345, 76) . ";word_wrap=1;$std"),
        button("pBudgetLeft", box(25, 504, 24, 16) . ";" . skin("ArrowLeft")),
        text("pBudgetValue", box(53, 501, 290, 20) . ";$mid;$head"),
        button("pBudgetRight", box(347, 504, 24, 16) . ";" . skin("ArrowRight"))));

my $frame = panel("pBackPanel", "texture=wnd_ramka;autosize=1;left=-50;top=-25;$rel",
    panel("pBackPanel_Right", "texture=wnd_ramka_1;autosize=1;left=759;top=5;$rel"),
    panel("pBg0", "texture=wnd_ramka_2;autosize=1;left=46;top=21;$rel"),
    (map { panel("pBg$_->[0]", "texture=$_->[1];texture_hires=1;autosize=1;left=46;top=21;$rel") }
        [1, "bg-fon04"], [2, "bg-fon02"], [3, "bg-fon05"]));

my $root = panel("pSwMpLobby", "width=800;height=600;align=ALH_CENTER ALV_CENTER",
    $frame,
    panel("pBG", "texture=bg-fon03;left=-5;top=-5"),
    $lobby, $team, $base, $news,
    panel("pWinTabs", "left=100;top=-42",
        map { (big_button("pWinTab$_", -15 + 160 * $_, 0), lit_button("pWinTab${_}On", -15 + 160 * $_, 0)) } 0 .. 3),
    big_button("pWinPrev", -24, 624, "WinButtonPrev", 105),
    big_button("pWinNext", 700, 634, "WinButtonNext", 105),
    button("pDisconnect", box(2, 2, 32, 32) . ";" . skin("ButSystemMenu")));

widget("SwMpLobby", "GUIWindow",
    "hot_key1=DIK_ESCAPE;hot_key1_action=A_RETURN;align=AL_CLIENT;exclusive=0", $root);

binmode STDOUT;
print join("\n", reverse @sections);
