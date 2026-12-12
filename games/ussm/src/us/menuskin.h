// Ultimate SuperSkidMarks Recomp: the menus, 16:9 ("Carbon" theme; 0.5.0: the only menus, no CLASSIC MODE).
// The game keeps running its own menus (gadget lists of its menu library); the port reads the gadget list on the
// screen (position, size, kind, texts: every value a cycle gadget can show, its current one) and draws it again in a
// 16:9 picture of its own. Layout (0.4.1 feedback):
//   - the menu area spans the whole width at the top: rows of buttons, columns as wide as the area allows; the main
//     menu is a table of 3 rows x 4 columns (START MATCH RACE, START CHAMPIONSHIP, LAPS, DIRECTION / SETUP PLAYERS,
//     SELECT CARS, race display, sound / README, resolution, display mode, EXIT). The cars of SELECT CARS and of the
//     leaderboard are the game's own pictures melted as a TV; the thumbnails of the track selection are the
//     remastered ones only, fading in and out
//   - under it the "pong" of the game at its own size (the 4:3 width of the original page): the picture of the four
//     cars enlarged smoothly, or the piece of the last track drawn from the remastered track; at its sides the word
//     REMASTERED scrolling down (left) and up (right)
//   - pages taller than the original menu window (the leaderboard) use the whole height, no pong
// Speed: the gadgets and the texts the program drew itself (read back with the font of the game) are read again only
// when the page changes (a fingerprint of the gadget list and of the pixels of the menu window), and only after the
// change has lasted two frames (the cycle gadgets show a value for one frame before the program corrects it);
// the menu area is drawn into a cached layer, each frame adds only the pong, the side bands and the pointer.
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include "formats/palette.h"
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace us {

class MenuSkin {
public:
    // true when a menu of the game is on the screen (its pointer is shown)
    static bool active(const amiga::Machine& m, uint32_t a5);
    // the picture of the game with its cars melted as a TV (us/tvblend.h): the cars of SELECT CARS and of the
    // leaderboard are taken from it (nullptr = the framebuffer); set before render, every frame
    void setPicture(const std::vector<uint32_t>* pic) { picture_ = pic; }
    // the look: "amiga" (the colours of the original menus, the default) or "carbon" (dark)
    void setTheme(const std::string& name);
    // the bitmap of the last track raced (the pong shows a piece of it after a race)
    void setTrack(uint32_t bmp) { trackBmp_ = bmp; }
    // the menu into out (W x H, 16:9, H a multiple of 572 looks best), pointer of the PC at (px, py) of out; the
    // game's pointer moved to the gadget under it (or out of the way). False: nothing drawn (not a menu).
    // followGame (a controller in use): the game's own pointer is left where the game puts it, the gadget under it
    // is the one highlighted and the PC pointer is drawn on it ((px, py) changed to that place)
    bool render(amiga::Machine& m, uint32_t a5, int W, int H, int& px, int& py, std::vector<dm::Rgb>& out, bool followGame = false);
    // a controller on a page (0 up, 1 down, 2 left, 3 right): the next gadget in that direction in this layout
    // becomes the one the game acts on with fire (the game's own moves follow the 4:3 places of the original)
    bool navigate(amiga::Machine& m, uint32_t a5, int dir);
    int focusIdx(const amiga::Machine& m, uint32_t a5) const;   // the gadget the game acts on with fire
    // the lowest row of the picture (H high) the PC pointer may reach: the menu area, the pong is below
    int pointerBottom(int H) const;
    int page() const { return li_; }                 // gadget list of the page drawn last (-1 none)
    bool settled() const { return settled_; }
    // README FILES (list 2): ABOUT ACID, EXTRA INFO and ABOUT X86-64 PORTING (ABOUT BLITZ2 on the CD) do nothing in
    // Super Skidmarks+: the port shows the page in place of the pong, a page always open (the first at first), the
    // button of the page shown highlighted (2026-11-29). ABOUT ACID and EXTRA INFO are the game's own texts
    // (Gfx/crash4.iff of the player's copy) with the changes of the port; the third is ours.
    // infoUnder(): the button under the pointer / chosen (-1 none); openInfo(n) shows a page from its top;
    // scrollInfo(lines) (wheel, Page Up/Down); infoMouse(down) with the left button (the scroll bar is dragged);
    // infoPanelUnder(): the pointer is on the page (its clicks are not the game's)
    int infoUnder() const;
    void openInfo(int n) { if (n != info_) { info_ = n; scroll_ = 0; layerKey_ = 0; } }
    void closeInfo() { info_ = -1; }
    bool infoOpen() const { return info_ >= 0; }
    void scrollInfo(int lines);
    void infoMouse(bool down);
    bool infoPanelUnder() const;
    int infoPage() const { return infoVis_; }        // lines of the page shown at once
    int infoShown() const { return info_; }
    void pageInfo();                                 // the next screenful of the page, back to its top after the last
    void setVersions(const std::string& game, const std::string& app) { verGame_ = game; verApp_ = app; }
    bool editing() const { for (const auto& g : gs_) if (g.editing) return true; return false; }   // a name being written        // the page drawn is the one on the game's screen (not one waiting)
    bool hasPong() const { return pong_; }           // the page leaves the pong visible (its paddles follow the mouse)
    int hovered() const { return hoverGad_; }        // gadget of the game under the pointer (-1 none)
    // the left button (or fire of the controller) is held: the gadget under the pointer / chosen is drawn pressed
    void setPressed(bool on) { pressed_ = on; }

    struct Gad {
        int idx = 0, x = 0, y = 0, w = 0, h = 0, type = 0, cur = 0, count = 0;
        std::vector<std::string> alts;
        std::string text;
        std::vector<std::pair<int, std::string>> segs; int segEnd = 0, segW = 0;   // leaderboard rows: the parts and their places
        // leaderboard rows: parts the program wrote in a font of its own that is not topaz (BEST ( 0:16.7) of the
        // computer's cars, 0.5.4): kept as pictures of their ink, at their places like segs
        struct Ink { int rx = 0, w = 0, h = 0; std::vector<uint8_t> px; };
        std::vector<Ink> inks;
        int ox = 0, oy = 0, ow = 0, oh = 0;          // layout, pixels of the picture
        bool clickable = false, full = false, image = false, thumb = false, merged = false;
        bool off = false;                            // switched off by the page: an empty place
        bool disabled = false;                       // shown but not to be chosen (RESOLUTION in FULLSCREEN)
        bool edit = false;                           // a text field (type 2): the name of a player
        bool editing = false; int caret = -1;        // the field being written in, the place of its cursor
        int player = 0;                              // SETUP PLAYERS: the player of the field or control (1-8)
        bool lit = false;                            // the game's own highlight (white text: the controller's choice)
        int name = -1;                               // image gadgets: the button under it (drawn inside the cell)
        uint64_t veh = 0; uint32_t paint = 0;        // image gadgets: the vehicle shown (0 = the game's picture)
        int car = -1;                                // leaderboard rows: the car record of the row (0-7)
        std::string vehName;                         // SELECT CARS: the vehicle shown (Vehicles/<name>)
    };
private:
    void readPage(amiga::Machine& m, uint32_t a5, int li, int n, uint32_t arr);
    void layout(int W, int H);
    void drawLayer(amiga::Machine& m, int W, int H, int only = -1, std::vector<dm::Rgb>* dst = nullptr);
    void drawPong(const amiga::Machine& m, int W, int H, std::vector<dm::Rgb>& out);
    void drawBands(int W, int H, std::vector<dm::Rgb>& out);
    void drawThumbs(int W, int H, std::vector<dm::Rgb>& out);
    void drawBoardCars(const amiga::Machine& m, int W, int H, std::vector<dm::Rgb>& out);
    // the car of a leaderboard row as the game draws it (its picture, melted as a TV), 0x00RRGGBB, 0x01000000 = none
    bool rowCarPic(const amiga::Machine& m, const Gad& g, std::vector<uint32_t>& px, int& w, int& h) const;
    bool rowCarBox(const amiga::Machine& m, const Gad& g, int H, int& x0, int& x1, int& y0, int& y1, int& k) const;
    const std::vector<uint32_t>* picture_ = nullptr;
    int lbCarW_ = 0;
    double lastBright_ = 1.0;                        // the light of the game's menu in the last frame (its fades)
    int darkFrames_ = 0;
    bool sawDark_ = false;
    int listWait_ = 0;                               // frames since the game's list changed (not yet taken)
    bool settled_ = false;
    int info_ = -1, scroll_ = 0, infoVis_ = 1, infoTotal_ = 0;
    bool dragging_ = false;
    int lastPx_ = -1000, lastPy_ = -1000;
    int panelX0_ = 0, panelY0_ = 0, panelX1_ = -1, panelY1_ = -1, barX0_ = 0, barY0_ = 0, barX1_ = -1, barY1_ = -1;
    std::vector<std::string> infoText_[3];
    const std::vector<std::string>& infoLines(int n);
    void infoGeometry(int W, int H, int& x0, int& y0, int& w, int& h, int& sc) const;
    int infoGadget(int n) const;                     // the button of page n (-1 none)
    std::string verGame_, verApp_;
    void drawInfo(int W, int H, std::vector<dm::Rgb>& out);                           // the game's fade went dark since a new page began                                 // the leaderboard: width of the column of the cars
    // the thumbnails of the track selection (columns 0-5): the place in the picture, the track shown and the one
    // the page asks for, the fade
    struct ThumbFade {
        int x = 0, y = 0, w = 0, h = 0, target = -1, shown = -1;
        bool live = false;
        double alpha = 0;
        std::vector<dm::Rgb> scaled; int sw = 0, sh = 0, scaledFor = -1;
    };
    ThumbFade fade_[6];
    std::chrono::steady_clock::time_point fadeClock_ = std::chrono::steady_clock::now();

    int li_ = -1;
    std::vector<Gad> gs_;
    std::string title_;
    bool pong_ = true;                               // the page leaves the pong visible
    uint64_t key_ = 0, pendingKey_ = 0;              // fingerprint of the page drawn, and of a new one waiting
    int pendingN_ = 0;
    int prevPx_ = -100, prevPy_ = -100;              // the game's pointer in the last frame (drawn there)
    bool have_ = false;
    int hover_ = -1, hoverName_ = -1, hoverGad_ = -1;
    bool pressed_ = false;
    int layoutW_ = 0, layoutH_ = 0;
    // the cached layer
    std::vector<dm::Rgb> layer_;
    int layerW_ = 0, layerH_ = 0, layerHover_ = -2, layerHoverName_ = -2;
    uint64_t layerKey_ = 0;
    unsigned layerGen_ = 0;                          // CarArt::generation() when the layer was made
    // the file of tracks of the selection page (-32636(a5): 1-4 = TRACK1-4, set when the page of tracks is read):
    // the thumbnail of column c is track (file - 1) * 6 + c, known before the game has drawn its own thumbnails
    // (2026-11-30: they appeared one by one while the game decrunched them; now all at once, no fade)
    int trackFile_ = 0;
    // (before the first page is read the variable is 0 or -1: the page opens on the first file, TRACK1)
    int fileTrack(int col) const { return (trackFile_ >= 1 && trackFile_ <= 4 ? trackFile_ - 1 : 0) * 6 + col; }
    bool thumbsPending_ = false;                     // a thumbnail drawn from the classic picture while the pool loads
    int thumbTries_ = 0;
    // the side bands: the word, rotated, drawn again every frame (2026-11-29: each letter waves and two coloured
    // copies of it shake behind, as the CSS "rainbow wave" + "glitch distortion" the player showed)
    std::vector<uint8_t> band_;                      // bandW_ x bandLen_ colour numbers, reads from the bottom up
    int bandW_ = 0, bandLen_ = 0;
    std::chrono::steady_clock::time_point bandClock_ = std::chrono::steady_clock::now();
    uint64_t frame_ = 0;
    // the picture under the pong (2026-11-29): ours (us/wallpaper.h) in place of the game's picture of the four cars;
    // the game's picture is recognised by samples learned before the first race (its fades follow the game's)
    uint32_t photoRef_[192] = {};
    bool photoHas_[192] = {};
    double photoRefMean_ = 0;
    std::vector<dm::Rgb> wall_;                      // the wallpaper at the size of the pong
    int wallW_ = 0, wallH_ = 0;
    // the pong over a track: where its piece is in the last track
    uint32_t trackBmp_ = 0;
    uint64_t pongKey_ = 0;
    int trackOx_ = -1, trackOy_ = -1, trackN_ = -1, searchWait_ = 0;
    // the pong as last shown, kept while the game's pong cannot be read (2026-11-30 feedback): on the page that
    // loads a track (list 9: the game clears and decrunches the next track into the memory the pong shows: white
    // kerbs turned black, the picture went black or showed a wrong piece) and whenever the pong is black or of one
    // colour; the ball and the paddles are still drawn over it
    std::vector<dm::Rgb> pongSnap_;
    int liNow_ = -1;                                 // the game's list in this frame (the page taken may be older)
    int snapW_ = 0, snapH_ = 0;
    uint32_t idxCol_[16] = {};
    std::vector<int> pxL_, pxA_, pxF_, pyL_, pyA_, pyF_;   // the pong: source pixel / weight / nearest per output column and row                       // the colour on the screen of each colour of the track
};

} // namespace us
