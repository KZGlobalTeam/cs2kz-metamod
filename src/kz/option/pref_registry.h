#pragma once
#include "kz/kz.h"
#include "kz/option/menu/model.h"

#include <vector>

namespace KZ::prefs
{
	struct Entry
	{
		const char *key {};
		KZOptStorage storage {};
		const KZOptItem *item {}; // where the default comes from; stable once every service has registered
		bool isY {};              // set if this Position entry is the y key and not the x key
		i32 section = -1;         // -1 if the page has no prefName
	};

	// The entries of the menu pages named name.
	struct Section
	{
		const char *name {};
		std::vector<i32> entries;
	};

	// Built from KZ::menu::GetTree() on first use so registration order does not matter.
	const std::vector<Entry> &GetRegistry();
	const std::vector<Section> &GetSections();
	const Entry *FindEntry(const char *key);

	// The plain value with a vector written as x,y,z and a string possibly empty.
	// Falls back to the registered default if the player never set it.
	// Returns false if there is no default to fall back to either.
	bool ReadValue(KZPlayer *player, const Entry &entry, char *out, i32 outLen);

	bool ApplyValue(KZPlayer *player, const Entry &entry, const char *value);

	void Init();
	void RegisterMenu(KZOptNode *node);
	void OnClientDisconnect(CPlayerSlot slot);
} // namespace KZ::prefs
