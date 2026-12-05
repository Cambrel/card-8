// Shelf.h — the screen the library and Splore share: the chosen cart's label
// at its own size on the left (the labels are a strip that runs with the
// wheel), the names as a wheel on the right with a lens over the chosen one,
// and behind it all the label's own colours. Everything eases.
//
// What is listed, and what the top and bottom lines of the panel say, comes
// from whoever opened it (a Client).
#pragma once
#include <Arduino.h>

#include "Board.h"
#include "Ui.h"

namespace shelf {

// Where things are, for clients drawing their own lines.
constexpr int COVER_X = 4, COVER_Y = 3, COVER_R = 8;   // the label, at rest
constexpr int PX0 = 140, PX1 = 236;                    // the panel right of it
constexpr int TOP_Y = 12, BOTTOM_Y = 120;              // its top line's baseline; its bottom line's key caps
constexpr ui::Rgb UNHIDDEN = 0xFF9CB4;                 // a cart normally left out, shown because it was asked for
constexpr int TILE_BAR_Y = COVER_Y + 100;              // a tile that moves: its 4-pixel strip (see Client::tileMoves)

// What a shelf shows. The drawing calls come once per band of every frame:
// they must only draw (no SD card, no network), from what is already known.
struct Client {
    virtual ~Client() {}
    virtual int count() = 0;
    virtual const char *title(int i) = 0;
    virtual ui::Rgb colour(int i);                      // of its name (default: the usual)
    virtual int icon(int i) { return -1; }              // a ui::Icon before its name, or -1
    virtual ui::Rgb iconColour(int i);                  // (default: pink)
    // Its label, 128x128 colour numbers, into px (off the SD card: called only
    // while nothing moves). False: it has none.
    virtual bool label(int i, uint8_t *px) = 0;
    // An entry that is not a cart draws itself instead of a label...
    virtual bool isTile(int i) { return false; }
    virtual void tile(int i, int x, int y, int r, int a) {}
    virtual const ui::Mesh &tileMesh(int i);            // ...over this backdrop
    // A tile with something moving in rows [TILE_BAR_Y, TILE_BAR_Y + 4) (a bar):
    // while it is the chosen one, those rows are painted again 60 times a second.
    virtual bool tileMoves(int i) { return false; }
    virtual void top(int a, int dx) = 0;                // the panel's top line (a: how solid; dx: sliding in)
    virtual void bottom(int a, int dx) = 0;             // its bottom line
    virtual void over(int chosen) {}                    // on the chosen label, once the wheel is still
    virtual void nothing(int a, int dx) {}              // under the lens, when there is nothing to choose
};

// Takes the memory for `labels` labels (16 KB each: the chosen one and the
// neighbours it can keep) and shows c's list with entry `chosen` under the lens.
// fromGame: the screen still shows a game and its key hints; the label glides
// back from there.
void open(Client *c, int labels, int chosen, bool fromGame);
void close();                     // gives the memory back

// One turn: moves what moves, paints what changed, reads the labels wanted
// (when all is still), and waits a moment for a key. True: k is a key.
bool turn(board::Key &k);

int chosen();
void move(int by);                // the wheel turns (stops at the ends)
void choose(int i);               // straight to i, no turning
void listChanged();               // the client's list is another one now: labels are forgotten
// Entries were added or taken away before the chosen one (by > 0: added): the
// same entry stays chosen, and nothing on the screen jumps.
void shift(int by);
void repaint();                   // something the client draws has changed

// The chosen cart starts: the panel fades, its label glides to where the game
// will be and the key hints come up round it (brand::launch has the last word).
void launch(const char *title);

// The chosen entry's label, if it is in memory and has one (else nullptr).
const uint8_t *chosenLabel();

// At the foot of the chosen label (from a client's over()): why this cart is
// normally left out.
void whyChip(const char *why);

// Tiles for entries that are not carts, drawn where a label would be:
void plainTile(int x, int y, int r, int a, const char *says);          // what a cart without a label gets
void hiddenTile(int x, int y, int r, int a, int n, bool showing);       // "n hidden": the carts left out

}  // namespace shelf
