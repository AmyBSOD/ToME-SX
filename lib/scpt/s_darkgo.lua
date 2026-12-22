-- handle the lorien school

DARKGOD_CHEATSHEET = add_spell
{
	["name"] =      "Cheat Sheet",
	["school"] =    {SCHOOL_DARKGOD, SCHOOL_DIVINATION},
	["level"] =     1,
	["mana"] =      200,
	["mana_max"] =  500,
	["fail"] =      5,
	-- Uses piety to cast
	["piety"] =     TRUE,
	["stat"] =      A_WIS,
	["random"] = 	SKILL_SPIRITUALITY,
	["spell"] =     function()
		local obvious
		obvious = is_obvious(set_tim_cheatsheet(15 + get_level(DARKGOD_CHEATSHEET, 25)), obvious)
		return TRUE
	end,
	["info"] =      function()
		return "dur "..(15 + get_level(DARKGOD_CHEATSHEET, 25))
	end,
	["desc"] =      {
			"Grants temporary super precognition."
	}
}

DARKGOD_CODEEDITING = add_spell
{
	["name"] =      "Code Editing",
	["school"] =    {SCHOOL_DARKGOD, SCHOOL_META},
	["level"] =     10,
	["mana"] =      250,
	["mana_max"] =  500,
	["fail"] =      10,
	-- Uses piety to cast
	["piety"] =     TRUE,
	["stat"] =      A_WIS,
	["random"] = 	SKILL_SPIRITUALITY,
	["spell"] =     function()
		local obvious
		obvious = is_obvious(set_tim_codeediting(10 + get_level(DARKGOD_CODEEDITING, 20), 1 + get_level(DARKGOD_CODEEDITING, 10) ), obvious)
		return TRUE
	end,
	["info"] =      function()
		return "dur "..(10 + get_level(DARKGOD_CODEEDITING, 20)).." power "..(1 + get_level(DARKGOD_CODEEDITING, 10))
	end,
	["desc"] =      {
			"Temporarily boosts your to-hit, to-damage, maximum HP and AC."
	}
}

DARKGOD_IRONMAN = add_spell
{
	["name"] =      "Ironman",
	["school"] =    {SCHOOL_DARKGOD, SCHOOL_EARTH},
	["level"] =     30,
	["mana"] =      10000,
	["mana_max"] =  10000,
	["fail"] =      35,
	-- Uses piety to cast
	["piety"] =     TRUE,
	["stat"] =      A_WIS,
	["random"] = 	SKILL_SPIRITUALITY,
	["spell"] =     function()
			    toggle_ironman_rooms()
			    return TRUE
	end,
	["info"] =      function()
			    return ""
	end,
	["desc"] =      {
			"Turns ironman mode on or off."
	}
}

DARKGOD_IDTRAP = add_spell
{
	["name"] =      "Identify Trap",
	["school"] =    {SCHOOL_DARKGOD, SCHOOL_MIND},
	["level"] =     40,
	["mana"] =      1000,
	["mana_max"] =  1000,
	["fail"] =      50,
	-- Uses piety to cast
	["piety"] =     TRUE,
	["stat"] =      A_WIS,
	["random"] = 	SKILL_SPIRITUALITY,
	["spell"] =     function()
			    id_trap_touch()
			    return TRUE
	end,
	["info"] =      function()
			    return ""
	end,
	["desc"] =      {
			"Identifies an adjacent trap on the ground."
	}
}

DARKGOD_SWITCHEROO = add_spell
{
	["name"] =      "Switcheroo",
	["school"] =    {SCHOOL_DARKGOD, SCHOOL_TEMPORAL},
	["level"] =     50,
	["mana"] =      50000,
	["mana_max"] =  50000,
	["fail"] =      65,
	-- Uses piety to cast
	["piety"] =     TRUE,
	["stat"] =      A_WIS,
	["random"] = 	SKILL_SPIRITUALITY,
	["spell"] =     function()
			    msg_print("A switcher appears, and you press it...")
			    cure_nasty_traps()
			    return TRUE
	end,
	["info"] =      function()
			    return ""
	end,
	["desc"] =      {
			"Cures all nasty trap effects whose level isn't higher than the",
			"current dungeon level."
	}
}

DARKGOD_GOI = add_spell
{
	["name"] =      "GOI",
	["school"] =    {SCHOOL_DARKGOD, SCHOOL_MANA},
	["level"] =     66,
	["mana"] =      10000,
	["mana_max"] =  15000,
	["fail"] =      75,
	-- Uses piety to cast
	["piety"] =     TRUE,
	["stat"] =      A_WIS,
	["random"] = 	SKILL_SPIRITUALITY,
	["spell"] =     function()
			    set_invuln(3 + get_level(DARKGOD_GOI, 4))
			    return TRUE
	end,
	["info"] =      function()
		return "dur "..(3 + get_level(DARKGOD_GOI, 4))
	end,
	["desc"] =      {
			"Makes you invulnerable for a few turns.",
			"Performing a combat action will cancel the effect."
	}
}

