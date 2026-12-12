// SkidMarks Recomp: the menus in 16:9 (main menu, GAME OPTIONS, SELECT CAR): always (0.9.0: no more CLASSIC mode); only
// when the game's pictures cannot be read are the pages shown as the game draws them, with the port's 4:3 main menu.
// The three pages share one look, at the resolution of the screen:
//   - the blueprint grid of the original title screen, drawn again and carried across the whole width;
//   - side bands with "REMASTERED" running vertically (left: upwards, right: downwards), in the letters of the logo;
//   - letters and logos as pixel art enlarged by whole pixels (pixart.h): the SKIDMARKS and ACID logos, the page
//     titles, the labels and the values of GAME OPTIONS are the pixels of the player's own game files (traced at run
//     time: nothing of the original is in the repository), the menu font is the game's options font completed with
//     signs drawn for this project (menufont.h); outline, extrusion, shadow and gradient are ours, in pixels too;
//   - SELECT CAR: frames, lines and the OK buttons ours; the four cars and the large picture of the car in focus are
//     the game's own pictures, whole (0.9.0).
// The pages of the game are only read (what is in focus, which values are shown), never shown enlarged.
// Three looks (menu_style in widemarks.ini): 0 CLASSIC (the game's pixels, x4, default), 1 MODERN (Scale2x, bevel,
// deeper extrusion), 2 ARCADE (Scale2x, white sticker rim, chrome faces).
// drawCars(classic = true) (the game's car pictures cut out of the page) is no longer used by the game: CLASSIC shows
// the game's own pages. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/palette.h"
#include "sk/mainmenu.h"
#include "ui/pixart.h"
#include <array>
#include <map>
#include <string>
#include <vector>

namespace sk {

class MenuGfx {
public:
    static MenuGfx& instance();
    // reads logos, titles and font from the game files (Files must be ready). note: what is missing, if anything
    bool prepare(std::string& note);
    bool ready() const { return ready_; }

    enum class Page { None, Title, Options, Car };
    // the layout for this Amiga page (640 x 560); title: the main menu is on screen
    Page recognise(const std::vector<dm::Rgb>& view, int vw, int vh, bool title) const;
    // the page in 16:9 into out (ow x oh); seconds: clock of the scrolling bands and of the animations
    void compose(Page p, const std::vector<dm::Rgb>& view, int vw, int vh, const MainMenu& menu, const MenuSettings& s,
                 std::vector<dm::Rgb>& out, int ow, int oh, double seconds);

    // a line of text in the remastered look of the menus (pixel art of the menu font), centred on (cx, cy) of out,
    // about h output pixels high; colour as the titles (0 white, 1 yellow). Used for the titles of the game pages
    // shown enlarged in REMASTERED MODE (PRACTISE on the track page, menuart.cpp). False when not ready.
    // a title of a game page (PRACTISE on the track page) in the look of the remastered titles (OPTIONS, SELECT
    // CAR): the game's own letters, taken from the page (vw x vh hires pixels, lines doubled: x0..x1, y0..y1 in
    // page pixels), drawn as pixel art like the other title brushes, centred on (cx, cy) of out
    bool drawPageTitle(const std::vector<dm::Rgb>& view, int vw, int x0, int y0, int x1, int y1,
                       std::vector<dm::Rgb>& out, int ow, int oh, int cx, int cy);
    bool drawLabel(const std::string& t, std::vector<dm::Rgb>& out, int ow, int oh, int cx, int cy, int h, int colour = 0);

    // The mouse (0.9.0). mainRowAt: the entry of the main menu (MainMenu::Item, -1 none) under (x, y) of a picture
    // ow x oh as compose() draws it. pageItemAt / pageFocus: SELECT CAR = 0-3 the cars, 4 OK; GAME OPTIONS = 0-3 the
    // rows, 4 OK (-1: none / not recognised); the game moves between them with the stick up and down.
    int mainRowAt(const MainMenu& menu, const MenuSettings& s, int ow, int oh, int x, int y) const;
    static int pageItemAt(Page p, int ow, int oh, int x, int y);
    // the pop-up of the main menu (QUIT GAME? / START ANYWAY?): 0 YES, 1 NO, -1 none under (x, y)
    static int confirmButtonAt(const MainMenu& menu, int ow, int oh, int x, int y);
    static int pageFocus(Page p, const std::vector<dm::Rgb>& view);
    // the pointer of the PC (the arrow of Ultimate SuperSkidMarks Recomp), its tip at (x, y)
    static void drawPointer(std::vector<dm::Rgb>& out, int ow, int oh, int x, int y);

    // side bands: 0 the grid of the page, 1 dark blue, 2 black (menu_bands in widemarks.ini)
    int bands = 1;
    static const char* bandName(int b);
    // the look: 0 classic, 1 modern, 2 arcade (menu_style in widemarks.ini)
    int style = 0;
    // SELECT CAR: the kind of car of each of the four players (0 Porsche, 1 Camaro, 2 pick-up, 3 buggy), as the
    // game has it (sk::carTypes); set before compose()
    int carType[4] = {0, 1, 2, 3};
    static const char* styleName(int s);
    static int styleFromName(const std::string& n);

private:
    struct Text { wm::pix::Sprite sp; int px = 1, w = 0, h = 0; };     // w, h: of the letters, output pixels
    bool ready_ = false;
    std::vector<wm::pix::Bitmap> logoLetters_;            // SKIDMARKS, one bitmap per letter, all with the brush's height
    std::vector<int> logoX_;                          // x of each letter in the brush
    std::map<char, wm::pix::Bitmap> bandLetters_;         // S K I D M A R + E T (drawn for this project)
    wm::pix::Bitmap logo_, acid_, software_, optTitle_, carTitle_;
    std::map<char, wm::pix::Bitmap> font_;                // menu font, 9 rows high capitals
    int digitW_ = 7;                                  // width of every digit (tabular figures)
    int optW_ = 0, optH_ = 0, carW_ = 0, carH_ = 0;
    std::vector<uint8_t> optMask_, carMask_;          // white pixels of the title brushes (page recognition)

    // pictures made for one output size and look (made again when they change)
    int cacheW_ = 0, cacheH_ = 0, cacheBands_ = -1, cacheStyle_ = -1;
    int P_ = 4;                                       // output pixels per lores pixel of the page (whole)
    std::vector<dm::Rgb> background_;
    wm::pix::Sprite logoSp_, acidSp_, softSp_, optSp_, carSp_, bandL_, bandR_;
    std::vector<uint8_t> pageTitleKey_;
    wm::pix::Sprite pageTitleSp_;
    int pageTitlePx_ = 1, pageTitleW_ = 0, pageTitleH_ = 0;
    int artPx_ = 4;                                   // output pixels per pixel of the large art (logos, titles)
    std::map<std::string, Text> texts_;
    std::map<uint64_t, wm::pix::Sprite> values_;          // GAME OPTIONS values, by the hash of their pixels
    // SELECT CAR: the car in the large frame and since when
    int carShown_ = -1;
    double carSince_ = 0;
    Page lastPage_ = Page::None;
    double seconds_ = 0;                              // clock of the picture being made

    void build(int ow, int oh);
    bool epx() const { return style != 0 && P_ % 2 == 0; }
    wm::pix::Style look(int role, int colour) const;      // role: 0 logo, 1 title, 2 font, 3 value; colour as text()
    wm::pix::Sprite art(const wm::pix::Bitmap& b, int role, int colour, int& px) const;
    // a line of text in the menu font; px: output pixels per font pixel; colour: 0 white, 1 yellow, 2 grey, 3 small white
    const Text& text(const std::string& t, int px, int colour, bool refine = false);
    int textWidth(const std::string& t, int px) const;
    void drawBands(std::vector<dm::Rgb>& out, int ow, int oh, double seconds) const;
    void drawMainMenu(const MainMenu& menu, const MenuSettings& s, std::vector<dm::Rgb>& out, int ow, int oh);
    void drawOptions(const std::vector<dm::Rgb>& view, std::vector<dm::Rgb>& out, int ow, int oh, double seconds);
    void drawCars(const std::vector<dm::Rgb>& view, std::vector<dm::Rgb>& out, int ow, int oh, double seconds);
    void drawOk(std::vector<dm::Rgb>& out, int ow, int oh, bool focused, double seconds);
};

} // namespace sk
