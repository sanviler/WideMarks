// SkidMarks Recomp: the remastered graphics of the menu pages (mode REMASTERED). The pages stay the game's own Amiga
// pictures, enlarged; the parts recognised in them are drawn again at the resolution of the screen:
//   track selection / standings: the miniatures of the tracks (from the 4x tracks of the first start) and the four
//                                cars at the top (from our car sheets, in the colours of the players, soft shadow)
// A part is replaced only where the picture shows what is expected there (checked every frame), so a page that is
// not recognised simply stays as it is. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/palette.h"
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace sk {

class MenuArt {
public:
    static MenuArt& instance();
    // the tracks made at the first start (remastered/tracks): their miniatures are prepared in the background
    void setTracksDir(const std::string& dir);
    // the Amiga page (vw x vh, 640 x 560) enlarged into out (ow x oh), as Renderer::fit, with the remastered parts
    void fit(const std::vector<dm::Rgb>& view, int vw, int vh, std::vector<dm::Rgb>& out, int ow, int oh);
    int replaced = 0;
    // the kind of car of each of the four players (0 Porsche, 1 Camaro, 2 pick-up, 3 buggy): sk::carTypes
    int carType[4] = {0, 1, 2, 3};                        // parts drawn again in the last picture (technical overlay)
    // the paint of a car drawn in the picture, in the rectangle (x, y, w, h): base comes in as the expected colour and
    // stays if it has the most common saturated hue of the rectangle, else it becomes the most common tone of that hue
    // (the grid of the pages, black, white and greys are left out). false: no paint found (base unchanged)
    static bool paintOf(const std::vector<dm::Rgb>& view, int vw, int vh, int x, int y, int w, int h, dm::Rgb& base);

    struct Thumb { int w = 0, h = 0; std::vector<dm::Rgb> px; std::vector<dm::Rgb> small; };
private:
    std::string tracksDir_;
    std::future<std::vector<std::shared_ptr<Thumb>>> job_;
    std::vector<std::shared_ptr<Thumb>> thumbs_;      // set * 6 + track (null: none)
    std::vector<dm::Rgb> work_;
};

} // namespace sk
