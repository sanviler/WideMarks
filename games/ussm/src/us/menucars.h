// Ultimate SuperSkidMarks Recomp: the remastered cars in the menus (REMASTERED MODE): SELECT CARS (the pictures of
// the eight cars, recognised from the vehicle files of the game, Vehicles/<name>.set, read from the user's copy) and
// the leaderboard (the cars of the race records, by their paint). Only the vehicles with a remastered model.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include "formats/palette.h"
#include <string>
#include <vector>

namespace us {

void setVehicleDir(const std::string& dir);          // games/ussm/gamedata/Vehicles
// view: the 4:3 menu picture (vw x vh, hires pixels, two rows per line) with framebuffer pixel (fbX, fbY) at its
// top left corner
// the vehicle shown by an image gadget of SELECT CARS at framebuffer (gx, gy) gw x gh (0 = none of ours), its paint
// the vehicle SELECT CARS shows (the program's index -32674(a5) into its list of vehicles), 0 = none of ours
uint64_t selectedVehicle(const amiga::Machine& m, uint32_t a5, int car);   // car 0-7 = column of the page
// the vehicle SELECT CARS shows in column car (its file name, lower case: Vehicles/<name>.set), "" = none
std::string shownVehicle(const amiga::Machine& m, uint32_t a5, int car);
// picture n (0-799: slope * 32 + direction) of a vehicle, read from the player's copy (Vehicles/<name>.aga, packed
// with Crunch-Mania or not): 512 bytes (64 x 32, 2 bitplanes, rows of 8 + 8 bytes); empty = not there
const std::vector<uint8_t>& vehiclePicture(const std::string& name, int n);
uint64_t imageVehicle(const amiga::Machine& m, int gx, int gy, int gw, int gh, uint32_t& paint);
// the car whose sprite is on framebuffer lines y0..y1 of the leaderboard: its vehicle and paint
bool rowCar(const amiga::Machine& m, uint32_t a5, int y0, int y1, uint64_t& veh, uint32_t& paint);
// the leaderboard: the cars of its rows (framebuffer lines [first, second)), each car of the race to one row
void rowCars(const amiga::Machine& m, uint32_t a5, const std::vector<std::pair<int, int>>& rows, std::vector<uint64_t>& veh, std::vector<uint32_t>& paint,
             std::vector<int>* car = nullptr);   // car: the record (0-7) of each row, -1 = none
void menuCars(const amiga::Machine& m, uint32_t a5, std::vector<dm::Rgb>& view, int vw, int vh, int fbX, int fbY);

} // namespace us
