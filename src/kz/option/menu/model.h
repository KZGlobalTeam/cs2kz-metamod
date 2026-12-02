#pragma once
#include "kz/kz.h"

#include <string>
#include <vector>

// A registry of categories -> optional subcategories -> typed items.
// It is built by services at Init with the KZ::menu::Add* helpers and walked by KZMenuService.

enum class KZOptItemType
{
	Toggle,   // bool pref flipped inline
	Color,    // palette index that opens the swatch popup
	Font,     // font slug pref that opens the list popup (rows preview their own face)
	Position, // two int percent prefs (prefKey = x, yKey = y) that open the 2-axis stepper popup
	Size,     // one int px pref that opens the 1-axis stepper popup
	Vector,   // one vector pref that opens the 3-axis stepper popup
	Button,   // no value and a click runs onActivate
	Choice,   // arbitrary runtime option list that opens the list popup
	Order,    // arbitrary runtime list that opens the order popup where each row moves up or down
};

// Which typed accessor a preference is stored through for the generic export/import path.
enum class KZOptStorage
{
	None = 0,
	Bool,
	Int,
	Float,
	Str,
	Vector,
};

struct KZChoice
{
	std::string label;
	i64 id {};
	const char *colorClass {}; // NULL for the menu color
	bool selected {};          // for a list where more than one row can be on at once
};

// tag is opaque context passed to every callback so one free function can serve many items.
struct KZOptItem
{
	const char *phraseKey {};
	const char *subKey {}; // optional second line under the label
	// Greyed out and unclickable while any of these bool preferences is off.
	// Two is enough for the HUD where an element's own toggle gates the whole page and a row can gate itself on top.
	const char *enabledBy[2] {};
	bool enabledByDef[2] {}; // what each enabledBy preference reads as while the player has not set it
	bool dividerAfter {};    // draw a horizontal rule under this item
	bool solidOnly {};       // set on a Color item to hide the gradients for a consumer that cannot render one
	KZOptItemType type {};
	KZOptStorage storage {};         // how prefKey (and yKey) are stored; None: nothing to export
	const char *prefKey {};          // Toggle/Color/Font/Size; Position uses prefKey (x) + yKey
	const char *yKey {};             // Position only
	i32 lo {};                       // Size/Position range low (also Toggle unused)
	i32 hi {};                       // Size/Position range high
	i32 idef {};                     // Size/Toggle default; Position x default
	i32 iydef {};                    // Position y default
	Vector vdef {};                  // Vector default
	Color cdef {255, 255, 255, 255}; // Color default
	const char *sdef {};             // Font default slug
	const char *unit {};             // the suffix a Size item shows after the value
	i32 scale {};                    // a Size item's preference stores value / scale (0 or 1 = as-is)
	i64 tag {};                      // opaque and handed to the callbacks below

	// Choice and Order items rebuild this from getChoices each time the popup opens so runtime-only choices work.
	void (*getChoices)(KZPlayer *, i64 tag, std::vector<KZChoice> &) {};
	i64 (*getCurrent)(KZPlayer *, i64 tag) {};
	void (*onPick)(KZPlayer *, i64 tag, i64 id) {};
	// delta of an Order item is -1 to move the row up and 1 to move it down.
	void (*onMove)(KZPlayer *, i64 tag, i64 id, i32 delta) {};

	void (*onActivate)(KZPlayer *, i64 tag) {}; // Button
	void (*onInteract)(KZPlayer *, i64 tag) {}; // shows the "Move with mouse" button in a position item's stepper
	// Called when a popup for this item opens (begin) and closes (begin=false).
	void (*onEdit)(KZPlayer *, i64 tag, bool begin) {};
};

struct KZOptNode
{
	const char *phraseKey {};
	// The page's line in an export (setinfo kzp_<prefName>).
	// Required on a page with preferences.
	const char *prefName {};
	std::vector<KZOptItem> items;
	std::vector<KZOptNode *> subs; // heap nodes: pointers stay valid as the registry grows
};

namespace KZ::menu
{
	// Call from a service's Init.
	// Returns heap nodes with stable addresses.
	// prefName can be left out on a page that only holds subcategories or buttons.
	KZOptNode *AddCategory(const char *phraseKey, const char *prefName = nullptr);
	KZOptNode *AddSub(KZOptNode *parent, const char *phraseKey, const char *prefName = nullptr);

	void AddToggle(KZOptNode *node, const char *phraseKey, const char *prefKey, bool def, i64 tag = 0);
	// A toggle whose state and flip run through callbacks instead of a raw preference.
	void AddActionToggle(KZOptNode *node, const char *phraseKey, i64 (*getCurrent)(KZPlayer *, i64), void (*onActivate)(KZPlayer *, i64),
						 i64 tag = 0);
	void AddColor(KZOptNode *node, const char *phraseKey, const char *prefKey, const Color &def, i64 tag = 0,
				  void (*onEdit)(KZPlayer *, i64, bool) = nullptr);
	void AddFont(KZOptNode *node, const char *phraseKey, const char *prefKey, const char *def, i64 tag = 0,
				 void (*onEdit)(KZPlayer *, i64, bool) = nullptr);
	void AddPosition(KZOptNode *node, const char *phraseKey, const char *xKey, const char *yKey, i32 xDef, i32 yDef, i64 tag = 0,
					 void (*onEdit)(KZPlayer *, i64, bool) = nullptr);
	void AddSize(KZOptNode *node, const char *phraseKey, const char *prefKey, i32 def, i32 lo, i32 hi, i64 tag = 0,
				 void (*onEdit)(KZPlayer *, i64, bool) = nullptr);
	void AddVector(KZOptNode *node, const char *phraseKey, const char *prefKey, const Vector &def, i32 lo, i32 hi, i64 tag = 0,
				   void (*onEdit)(KZPlayer *, i64, bool) = nullptr);
	void AddButton(KZOptNode *node, const char *phraseKey, void (*onActivate)(KZPlayer *, i64), i64 tag = 0);
	void AddChoice(KZOptNode *node, const char *phraseKey, void (*getChoices)(KZPlayer *, i64, std::vector<KZChoice> &),
				   i64 (*getCurrent)(KZPlayer *, i64), void (*onPick)(KZPlayer *, i64, i64), i64 tag = 0);
	void AddOrder(KZOptNode *node, const char *phraseKey, void (*getChoices)(KZPlayer *, i64, std::vector<KZChoice> &),
				  void (*onMove)(KZPlayer *, i64, i64, i32), i64 tag = 0);

	void SetItemSubtext(KZOptNode *node, const char *phraseKey);
	void SetItemDivider(KZOptNode *node);
	// Declares the preference an action toggle or a choice persists to for export and import.
	// An Int choice must store the id of the picked row because the import only accepts those ids.
	void SetItemPref(KZOptNode *node, const char *prefKey, KZOptStorage storage, i32 idef = 0, const char *sdef = NULL);
	// Greys the item out and ignores clicks on it while the named bool preference is off.
	// Call it twice to require both.
	// A NULL key gates nothing.
	void SetItemEnabledBy(KZOptNode *node, const char *prefKey);
	// The suffix a Size item shows after its value ("px" unless set).
	void SetItemUnit(KZOptNode *node, const char *unit);
	// Step a Size item in whole units while the preference keeps a fraction of them.
	void SetItemScale(KZOptNode *node, i32 scale);
	// Keep gradients out of a color item's picker.
	void SetItemSolidOnly(KZOptNode *node);
	// Shows a button in a Position item's stepper that hands the value over to mouse editing.
	void SetItemInteract(KZOptNode *node, void (*onInteract)(KZPlayer *, i64));

	// Writes every value item in this node back to its registered default.
	// Items with no preference behind them are skipped.
	void ResetNode(KZPlayer *player, KZOptNode *node);

	const std::vector<KZOptNode *> &GetTree();
} // namespace KZ::menu
