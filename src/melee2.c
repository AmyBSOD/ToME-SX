/* File: melee2.c */

/* Purpose: Monster spells and movement */

/*
* Copyright (c) 1989 James E. Wilson, Robert A. Koeneke
*
* This software may be copied and distributed for educational, research, and
* not for profit purposes provided that this copyright and statement are
* included in all such copies.
*/

/*
* This file has several additions to it by Keldon Jones (keldon@umr.edu)
* to improve the general quality of the AI (version 0.1.1).
*/

#include "angband.h"

#define SPEAK_CHANCE 8
#define GRINDNOISE 20

#define FOLLOW_DISTANCE 6

/*
 * Based on mon_take_hit... all monster attacks on
 * other monsters should use
 */
bool mon_take_hit_mon(int s_idx, int m_idx, int dam, bool *fear, cptr note)
{
	monster_type *m_ptr = &m_list[m_idx], *s_ptr = &m_list[s_idx];

	monster_race *r_ptr = race_inf(m_ptr);

	s32b div, new_exp, new_exp_frac;

	/* Redraw (later) if needed */
	if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);

	/* Some mosnters are immune to death */
	if (r_ptr->flags7 & RF7_NO_DEATH) return FALSE;

	/* Wake it up */
	m_ptr->csleep = 0;

	/* Hurt it */
	m_ptr->hp -= dam;

	/* It is dead now... or is it? */
	if (m_ptr->hp < 0)
	{
		if (((r_ptr->flags1 & RF1_UNIQUE) && (m_ptr->status <= MSTATUS_NEUTRAL_P)) ||
		                (m_ptr->mflag & MFLAG_QUEST))
		{
			m_ptr->hp = 1;
		}
		else
		{
			char m_name[80];
			s32b dive = s_ptr->level;

			if (!dive) dive = 1;

			/* Extract monster name */
			monster_desc(m_name, m_ptr, 0);

			/* Make a sound */
			if ((r_ptr->flags3 & RF3_DEMON) ||
			                (r_ptr->flags3 & RF3_UNDEAD) ||
			                (r_ptr->flags2 & RF2_STUPID) ||
			                (r_ptr->flags3 & RF3_NONLIVING) ||
			                (strchr("Evg", r_ptr->d_char)))
			{
				sound(SOUND_N_KILL);
			}
			else
			{
				sound(SOUND_KILL);
			}

			/* Death by Missile/Spell attack */
			if (note)
			{
				cmonster_msg(TERM_L_RED, "%^s%s", m_name, note);
			}
			/* Death by Physical attack -- living monster */
			else if (!m_ptr->ml)
			{
				/* Do nothing */
			}
			/* Death by Physical attack -- non-living monster */
			else if ((r_ptr->flags3 & (RF3_DEMON)) ||
			                (r_ptr->flags3 & (RF3_UNDEAD)) ||
			                (r_ptr->flags2 & (RF2_STUPID)) ||
			                (r_ptr->flags3 & (RF3_NONLIVING)) ||
			                (strchr("Evg", r_ptr->d_char)))
			{
				cmonster_msg(TERM_L_RED, "%^s is destroyed.", m_name);
			}
			else
			{
				cmonster_msg(TERM_L_RED, "%^s is killed.", m_name);
			}

			dive = r_ptr->mexp * m_ptr->level / dive;
			if (!dive) dive = 1;

			/* Monster gains some xp */
			monster_gain_exp(s_idx, dive, FALSE);

			/* Monster lore skill allows gaining xp from pets */
			if ((get_skill(SKILL_LORE) > 0) && (s_ptr->status >= MSTATUS_PET))
			{
				/* Maximum player level */
				div = p_ptr->max_plv;

				/* Give some experience for the kill */
				new_exp = ((long)r_ptr->mexp * m_ptr->level) / div;

				/* Handle fractional experience */
				new_exp_frac = ((((long)r_ptr->mexp * m_ptr->level) % div)
				                * 0x10000L / div) + p_ptr->exp_frac;

				/* Keep track of experience */
				if (new_exp_frac >= 0x10000L)
				{
					new_exp++;
					p_ptr->exp_frac = new_exp_frac - 0x10000;
				}
				else
				{
					p_ptr->exp_frac = new_exp_frac;
				}

				/*
				 * Factor the xp by the skill level
				 * Note that a score of 100 in the skill makes the gain be 120% of the exp
				 */
				new_exp = new_exp * get_skill_scale(SKILL_LORE, 60) / 100;

				/* Gain experience */
				gain_exp(new_exp);
			}

			/* When an Unique dies, it stays dead */
			if (r_ptr->flags1 & (RF1_UNIQUE))
			{
				r_ptr->max_num = 0;
			}

			/* Generate treasure */
			monster_death(m_idx);

			/* Delete the monster */
			delete_monster_idx(m_idx);

			/* Not afraid */
			(*fear) = FALSE;

			/* Monster is dead */
			return (TRUE);
		}

	}

#ifdef ALLOW_FEAR

	/* Mega-Hack -- Pain cancels fear */
	if (m_ptr->monfear && (dam > 0))
	{
		int tmp = randint(dam);

		/* Cure a little fear */
		if (tmp < m_ptr->monfear)
		{
			/* Reduce fear */
			m_ptr->monfear -= tmp;
		}

		/* Cure all the fear */
		else
		{
			/* Cure fear */
			m_ptr->monfear = 0;

			/* No more fear */
			(*fear) = FALSE;
		}
	}

	/* Sometimes a monster gets scared by damage */
	if (!m_ptr->monfear && !(r_ptr->flags3 & (RF3_NO_FEAR)))
	{
		int percentage;

		/* Percentage of fully healthy */
		percentage = (100L * m_ptr->hp) / m_ptr->maxhp;

		/*
		* Run (sometimes) if at 10% or less of max hit points,
		* or (usually) when hit for half its current hit points
		*/
		if (((percentage <= 10) && (rand_int(10) < percentage)) ||
		                ((dam >= m_ptr->hp) && (rand_int(100) < 80)))
		{
			/* Hack -- note fear */
			(*fear) = TRUE;

			/* XXX XXX XXX Hack -- Add some timed fear */
			m_ptr->monfear = (randint(10) +
			                  (((dam >= m_ptr->hp) && (percentage > 7)) ?
			                   20 : ((11 - percentage) * 5)));
		}
	}

#endif /* ALLOW_FEAR */

	/* Not dead yet */
	return (FALSE);
}





/*
* And now for Intelligent monster attacks (including spells).
*
* Original idea and code by "DRS" (David Reeves Sward).
* Major modifications by "BEN" (Ben Harrison).
*
* Give monsters more intelligent attack/spell selection based on
* observations of previous attacks on the player, and/or by allowing
* the monster to "cheat" and know the player status.
*
* Maintain an idea of the player status, and use that information
* to occasionally eliminate "ineffective" spell attacks.  We could
* also eliminate ineffective normal attacks, but there is no reason
* for the monster to do this, since he gains no benefit.
* Note that MINDLESS monsters are not allowed to use this code.
* And non-INTELLIGENT monsters only use it partially effectively.
*
* Actually learn what the player resists, and use that information
* to remove attacks or spells before using them.  This will require
* much less space, if I am not mistaken.  Thus, each monster gets a
* set of 32 bit flags, "smart", build from the various "SM_*" flags.
*
* This has the added advantage that attacks and spells are related.
* The "smart_learn" option means that the monster "learns" the flags
* that should be set, and "smart_cheat" means that he "knows" them.
* So "smart_cheat" means that the "smart" field is always up to date,
* while "smart_learn" means that the "smart" field is slowly learned.
* Both of them have the same effect on the "choose spell" routine.
*/



/*
* Internal probability routine
*/
static bool int_outof(monster_race *r_ptr, int prob)
{
	/* Non-Smart monsters are half as "smart" */
	if (!(r_ptr->flags2 & (RF2_SMART))) prob = prob / 2;

	/* Roll the dice */
	return (rand_int(100) < prob);
}



/*
 * Remove the "bad" spells from a spell list
 */
static void remove_bad_spells(int m_idx, u32b *f4p, u32b *f5p, u32b *f6p, u32b *f11p, u32b *f13p, u32b *f14p)
{
	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	u32b f4 = (*f4p);
	u32b f5 = (*f5p);
	u32b f6 = (*f6p);
	u32b f11 = (*f11p);
	u32b f13 = (*f13p);
	u32b f14 = (*f14p);

	u32b smart = 0L;


	/* Too stupid to know anything */
	if (r_ptr->flags2 & (RF2_STUPID)) return;


	/* Must be cheating or learning */
	if (!smart_cheat && !smart_learn) return;


	/* Update acquired knowledge */
	if (smart_learn)
	{
		/* Hack -- Occasionally forget player status */
		if (m_ptr->smart && (rand_int(100) < 1)) m_ptr->smart = 0L;

		/* Use the memorized flags */
		smart = m_ptr->smart;
	}


	/* Cheat if requested */
	if (smart_cheat)
	{
		/* Know basic info */
		if (p_ptr->resist_acid) smart |= (SM_RES_ACID);
		if (p_ptr->oppose_acid) smart |= (SM_OPP_ACID);
		if (p_ptr->immune_acid) smart |= (SM_IMM_ACID);
		if (p_ptr->resist_elec) smart |= (SM_RES_ELEC);
		if (p_ptr->oppose_elec) smart |= (SM_OPP_ELEC);
		if (p_ptr->immune_elec) smart |= (SM_IMM_ELEC);
		if (p_ptr->resist_fire) smart |= (SM_RES_FIRE);
		if (p_ptr->oppose_fire) smart |= (SM_OPP_FIRE);
		if (p_ptr->immune_fire) smart |= (SM_IMM_FIRE);
		if (p_ptr->resist_cold) smart |= (SM_RES_COLD);
		if (p_ptr->oppose_cold) smart |= (SM_OPP_COLD);
		if (p_ptr->immune_cold) smart |= (SM_IMM_COLD);

		/* Know poison info */
		if (p_ptr->resist_pois) smart |= (SM_RES_POIS);
		if (p_ptr->oppose_pois) smart |= (SM_OPP_POIS);
		if (p_ptr->immune_pois) smart |= (SM_OPP_POIS);

		/* Know special resistances */
		if (p_ptr->resist_neth) smart |= (SM_RES_NETH);
		if (p_ptr->resist_lite) smart |= (SM_RES_LITE);
		if (p_ptr->resist_dark) smart |= (SM_RES_DARK);
		if (p_ptr->resist_fear) smart |= (SM_RES_FEAR);
		if (p_ptr->resist_conf) smart |= (SM_RES_CONF);
		if (p_ptr->resist_chaos) smart |= (SM_RES_CHAOS);
		if (p_ptr->resist_disen) smart |= (SM_RES_DISEN);
		if (p_ptr->resist_blind) smart |= (SM_RES_BLIND);
		if (p_ptr->resist_nexus) smart |= (SM_RES_NEXUS);
		if (p_ptr->resist_sound) smart |= (SM_RES_SOUND);
		if (p_ptr->resist_shard) smart |= (SM_RES_SHARD);
		if (p_ptr->reflect) smart |= (SM_IMM_REFLECT);

		/* Know bizarre "resistances" */
		if (p_ptr->free_act) smart |= (SM_IMM_FREE);
		if (!p_ptr->msp) smart |= (SM_IMM_MANA);
	}


	/* Nothing known */
	if (!smart) return;


	if (smart & (SM_IMM_ACID))
	{
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_BR_ACID);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BA_ACID);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_ACID);
	}
	else if ((smart & (SM_OPP_ACID)) && (smart & (SM_RES_ACID)))
	{
		if (int_outof(r_ptr, 80)) f4 &= ~(RF4_BR_ACID);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BA_ACID);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BO_ACID);
	}
	else if ((smart & (SM_OPP_ACID)) || (smart & (SM_RES_ACID)))
	{
		if (int_outof(r_ptr, 30)) f4 &= ~(RF4_BR_ACID);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BA_ACID);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BO_ACID);
	}


	if (smart & (SM_IMM_ELEC))
	{
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_BR_ELEC);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BA_ELEC);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_ELEC);
	}
	else if ((smart & (SM_OPP_ELEC)) && (smart & (SM_RES_ELEC)))
	{
		if (int_outof(r_ptr, 80)) f4 &= ~(RF4_BR_ELEC);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BA_ELEC);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BO_ELEC);
	}
	else if ((smart & (SM_OPP_ELEC)) || (smart & (SM_RES_ELEC)))
	{
		if (int_outof(r_ptr, 30)) f4 &= ~(RF4_BR_ELEC);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BA_ELEC);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BO_ELEC);
	}


	if (smart & (SM_IMM_FIRE))
	{
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_BR_FIRE);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BA_FIRE);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_FIRE);
	}
	else if ((smart & (SM_OPP_FIRE)) && (smart & (SM_RES_FIRE)))
	{
		if (int_outof(r_ptr, 80)) f4 &= ~(RF4_BR_FIRE);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BA_FIRE);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BO_FIRE);
	}
	else if ((smart & (SM_OPP_FIRE)) || (smart & (SM_RES_FIRE)))
	{
		if (int_outof(r_ptr, 30)) f4 &= ~(RF4_BR_FIRE);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BA_FIRE);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BO_FIRE);
	}


	if (smart & (SM_IMM_COLD))
	{
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_BR_COLD);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BA_COLD);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_COLD);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_ICEE);
	}
	else if ((smart & (SM_OPP_COLD)) && (smart & (SM_RES_COLD)))
	{
		if (int_outof(r_ptr, 80)) f4 &= ~(RF4_BR_COLD);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BA_COLD);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BO_COLD);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BO_ICEE);
	}
	else if ((smart & (SM_OPP_COLD)) || (smart & (SM_RES_COLD)))
	{
		if (int_outof(r_ptr, 30)) f4 &= ~(RF4_BR_COLD);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BA_COLD);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BO_COLD);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BO_ICEE);
	}


	if ((smart & (SM_OPP_POIS)) && (smart & (SM_RES_POIS)))
	{
		if (int_outof(r_ptr, 80)) f4 &= ~(RF4_BR_POIS);
		if (int_outof(r_ptr, 80)) f5 &= ~(RF5_BA_POIS);
		if (int_outof(r_ptr, 40)) f4 &= ~(RF4_BA_NUKE);
		if (int_outof(r_ptr, 40)) f4 &= ~(RF4_BR_NUKE);
	}
	else if ((smart & (SM_OPP_POIS)) || (smart & (SM_RES_POIS)))
	{
		if (int_outof(r_ptr, 30)) f4 &= ~(RF4_BR_POIS);
		if (int_outof(r_ptr, 30)) f5 &= ~(RF5_BA_POIS);
	}


	if (smart & (SM_RES_NETH))
	{
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_NETH);
		if (int_outof(r_ptr, 50)) f5 &= ~(RF5_BA_NETH);
		if (int_outof(r_ptr, 50)) f5 &= ~(RF5_BO_NETH);
	}

	if (smart & (SM_RES_LITE))
	{
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_LITE);
	}

	if (smart & (SM_RES_DARK))
	{
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_DARK);
		if (int_outof(r_ptr, 50)) f5 &= ~(RF5_BA_DARK);
	}

	if (smart & (SM_RES_FEAR))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_SCARE);
	}

	if (smart & (SM_RES_CONF))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_CONF);
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_CONF);
	}

	if (smart & (SM_RES_CHAOS))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_CONF);
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_CONF);
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_CHAO);
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BA_CHAO);
	}

	if (smart & (SM_RES_DISEN))
	{
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_BR_DISE);
	}

	if (smart & (SM_RES_BLIND))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BLIND);
	}

	if (smart & (SM_RES_NEXUS))
	{
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_NEXU);
		if (int_outof(r_ptr, 50)) f6 &= ~(RF6_TELE_LEVEL);
	}

	if (smart & (SM_RES_SOUND))
	{
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_SOUN);
	}

	if (smart & (SM_RES_SHARD))
	{
		if (int_outof(r_ptr, 50)) f4 &= ~(RF4_BR_SHAR);
		if (int_outof(r_ptr, 20)) f4 &= ~(RF4_ROCKET);
	}

	if (smart & (SM_IMM_REFLECT))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_COLD);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_FIRE);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_ACID);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_ELEC);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_POIS);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_NETH);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_WATE);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_MANA);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_PLAS);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_BO_ICEE);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_MISSILE);
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_ARROW_1);
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_ARROW_2);
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_ARROW_3);
		if (int_outof(r_ptr, 100)) f4 &= ~(RF4_ARROW_4);
	}

	if (smart & (SM_IMM_FREE))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_HOLD);
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_SLOW);
	}

	if (smart & (SM_IMM_MANA))
	{
		if (int_outof(r_ptr, 100)) f5 &= ~(RF5_DRAIN_MANA);
	}

	/* XXX XXX XXX No spells left? */
	/* if (!f4 && !f5 && !f6) ... */

	(*f4p) = f4;
	(*f5p) = f5;
	(*f6p) = f6;
	(*f11p) = f11;
	(*f13p) = f13;
	(*f14p) = f14;
}


/*
 * Determine if there is a space near the player in which
 * a summoned creature can appear
 */
static bool summon_possible(int y1, int x1)
{
	int y, x;

	/* changed by Amy because summons shouldn't just be shut down because you made a lame anti-summoning corridor... */
	return TRUE;

	/* Start at the player's location, and check 2 grids in each dir */
	for (y = y1 - 2; y <= y1 + 2; y++)
	{
		for (x = x1 - 2; x <= x1 + 2; x++)
		{
			/* Ignore illegal locations */
			if (!in_bounds(y, x)) continue;

			/* Only check a circular area */
			if (distance(y1, x1, y, x) > 2) continue;

			/* Hack: no summon on glyph of warding */
			if (cave[y][x].feat == FEAT_GLYPH) continue;
			if (cave[y][x].feat == FEAT_MINOR_GLYPH) continue;

			/* Nor on the between */
			if (cave[y][x].feat == FEAT_BETWEEN) return (FALSE);

			/* ...nor on the Pattern */
			if ((cave[y][x].feat >= FEAT_PATTERN_START)
			                && (cave[y][x].feat <= FEAT_PATTERN_XTRA2)) continue;

			/* Require empty floor grid in line of sight */
			if (cave_empty_bold(y, x) && los(y1, x1, y, x)) return (TRUE);
		}
	}

	return FALSE;
}



/*
 * Determine if a bolt spell will hit the player.
 *
 * This is exactly like "projectable", but it will return FALSE if a monster
 * is in the way.
 */
static bool clean_shot(int y1, int x1, int y2, int x2)
{
	int dist, y, x;

	/* Start at the initial location */
	y = y1, x = x1;

	/* See "project()" and "projectable()" */
	for (dist = 0; dist <= (p_ptr->nastytrap210 ? MAX_RANGE_MONST_ELONG : MAX_RANGE_MONST); dist++)
	{
		/* Never pass through walls */
		if (dist && (!cave_sight_bold(y, x) || !cave_floor_bold(y, x))) break;

		/* Never pass through monsters */
		if (dist && cave[y][x].m_idx > 0)
		{
			if (is_friend(&m_list[cave[y][x].m_idx]) < 0) break;
		}

		/* Check for arrival at "final target" */
		if ((x == x2) && (y == y2)) return (TRUE);

		/* Calculate the new location */
		mmove2(&y, &x, y1, x1, y2, x2);
	}

	/* Assume obstruction */
	return (FALSE);
}


/*
 * Cast a bolt at the player
 * Stop if we hit a monster
 * Affect monsters and the player
 */
static void bolt(int m_idx, int typ, int dam_hp)
{
	int flg = PROJECT_STOP | PROJECT_KILL;

	/* Target the player with a bolt attack */
	(void)project(m_idx, 0, p_ptr->py, p_ptr->px, dam_hp, typ, flg);
}

static void bolt_cantreflect(int m_idx, int typ, int dam_hp)
{
	int flg = PROJECT_STOP | PROJECT_KILL | PROJECT_ONLYDODGE;

	/* Target the player with a bolt attack */
	(void)project(m_idx, 0, p_ptr->py, p_ptr->px, dam_hp, typ, flg);
}


/*
 * Return TRUE if a spell is good for hurting the player (directly).
 */
static bool spell_attack(int spell)
{
	/* Eldritch horror blast by Amy (RF2_ELDRITCH_HORROR) */
	if (spell == 45) return (TRUE);

	/* All RF4 spells hurt (except for shriek, multiply, summon animal) */
	if (spell >= 96 + 3 && spell <= 96 + 31) return (TRUE);

	/* Various "ball" spells (RF5_BA_ACID and others) */
	if (spell >= 128 && spell <= 128 + 8) return (TRUE);

	/* "Cause wounds" and "bolt" spells (RF5_CAUSE_something, RF5_BO_ACID etc.) */
	if (spell >= 128 + 12 && spell <= 128 + 26) return (TRUE);

	/* Hand of Doom (RF6_HAND_DOOM) */
	if (spell == 160 + 1) return (TRUE);

	/* RF11 spells */
	if (spell >= 320 + 0 && spell <= 320 + 31) return (TRUE);

	/* RF12 spells */
	if (spell >= 352 + 0 && spell <= 352 + 31) return (TRUE);

	/* Doesn't hurt */
	return (FALSE);
}


/*
 * Return TRUE if a spell is good for escaping.
 */
static bool spell_escape(int spell)
{
	/* Blink or Teleport (RF6_BLINK, RF6_TPORT) */
	if (spell == 160 + 4 || spell == 160 + 5) return (TRUE);

	/* Teleport the player away (RF6_TELE_AWAY, RF6_TELE_LEVEL) */
	if (spell == 160 + 7 || spell == 160 + 8) return (TRUE);

	/* Isn't good for escaping */
	return (FALSE);
}

/*
 * Return TRUE if a spell is good for annoying the player.
 */
static bool spell_annoy(int spell)
{
	/* Shriek (RF4_SHRIEK) */
	if (spell == 96 + 0) return (TRUE);

	/* Brain smash, et al (added curses) RF5_MIND_BLAST, RF5_CAUSE_something... */
	if (spell >= 128 + 9 && spell <= 128 + 14) return (TRUE);

	/* Scare, confuse, blind, slow, paralyze - RF5_SCARE ... RF5_HOLD */
	if (spell >= 128 + 27 && spell <= 128 + 31) return (TRUE);

	/* Teleport to (RF6_TELE_TO) */
	if (spell == 160 + 6) return (TRUE);

#if 0
	/* Hand of Doom */
	if (spell == 160 + 1) return (TRUE);
#endif

	/* Darkness, make traps, cause amnesia (RF6_DARKNESS, RF6_FORGET ...) */
	if (spell >= 160 + 9 && spell <= 160 + 11) return (TRUE);

	/* Doesn't annoy */
	return (FALSE);
}

/*
 * Return TRUE if a spell summons help.
 */
static bool spell_summon(int spell)
{
	/* RF4_S_ANIMAL, RF6_S_ANIMALS, RF6_RAISE_DEAD */
	if (spell == 96 + 2 || spell == 160 + 3 || spell == 160 + 12) return (TRUE);
	/* Other RF6 summon spells */
	if (spell >= 160 + 13 && spell <= 160 + 31) return (TRUE);
	/* RF13 summon spells */
	if (spell >= 384 + 0 && spell <= 384 + 31) return (TRUE);
	/* RF14 summon spells */
	if (spell >= 416 + 0 && spell <= 416 + 31) return (TRUE);

	/* Doesn't summon */
	return (FALSE);
}


/*
 * Return TRUE if a spell is good in a tactical situation.
 */
static bool spell_tactic(int spell)
{
	/* Blink (RF6_BLINK) */
	if (spell == 160 + 4) return (TRUE);

	/* Not good */
	return (FALSE);
}


/*
 * Return TRUE if a spell hastes.
 */
static bool spell_haste(int spell)
{
	/* Haste self (RF6_HASTE) */
	if (spell == 160 + 0) return (TRUE);

	/* Not a haste spell */
	return (FALSE);
}


/*
 * Return TRUE if a spell is good for healing.
 */
static bool spell_heal(int spell)
{
	/* Heal (RF6_HEAL) */
	if (spell == 160 + 2) return (TRUE);

	/* No healing */
	return (FALSE);
}


/*
 * Have a monster choose a spell from a list of "useful" spells.
 *
 * Note that this list does NOT include spells that will just hit
 * other monsters, and the list is restricted when the monster is
 * "desperate".  Should that be the job of this function instead?
 *
 * Stupid monsters will just pick a spell randomly.  Smart monsters
 * will choose more "intelligently".
 *
 * Use the helper functions above to put spells into categories.
 *
 * This function may well be an efficiency bottleneck.
 */
static int choose_attack_spell(int m_idx, int spells[], int num)
{
	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	int escape[256], escape_num = 0;
	int attack[256], attack_num = 0;
	int summon[256], summon_num = 0;
	int tactic[256], tactic_num = 0;
	int annoy[256], annoy_num = 0;
	int haste[256], haste_num = 0;
	int heal[256], heal_num = 0;

	int i;

	/* secret spell nastytrap by Amy: allow monster to cast any random spell, whether or not it actually has the spell in question */
	if (p_ptr->nastytrap168 && magik(1)) {
		switch (randint(145)) {
			default:
			case 1:
				return 96; /* RF4_SHRIEK */
			case 2:
				return 96 + 2; /* RF4_S_ANIMAL */
			case 3:
				return 96 + 3; /* RF4_ROCKET */
			case 4:
				return 96 + 4; /* RF4_ARROW_1 */
			case 5:
				return 96 + 5; /* RF4_ARROW_2 */
			case 6:
				return 96 + 6; /* RF4_ARROW_3 */
			case 7:
				return 96 + 7; /* RF4_ARROW_4 */
			case 8:
				return 96 + 8; /* RF4_BR_ACID */
			case 9:
				return 96 + 9; /* RF4_BR_ELEC */
			case 10:
				return 96 + 10; /* RF4_BR_FIRE */
			case 11:
				return 96 + 11; /* RF4_BR_COLD */
			case 12:
				return 96 + 12; /* RF4_BR_POIS */
			case 13:
				return 96 + 13; /* RF4_BR_NETH */
			case 14:
				return 96 + 14; /* RF4_BR_LITE */
			case 15:
				return 96 + 15; /* RF4_BR_DARK */
			case 16:
				return 96 + 16; /* RF4_BR_CONF */
			case 17:
				return 96 + 17; /* RF4_BR_SOUN */
			case 18:
				return 96 + 18; /* RF4_BR_CHAO */
			case 19:
				return 96 + 19; /* RF4_BR_DISE */
			case 20:
				return 96 + 20; /* RF4_BR_NEXU */
			case 21:
				return 96 + 21; /* RF4_BR_TIME */
			case 22:
				return 96 + 22; /* RF4_BR_INER */
			case 23:
				return 96 + 23; /* RF4_BR_GRAV */
			case 24:
				return 96 + 24; /* RF4_BR_SHAR */
			case 25:
				return 96 + 25; /* RF4_BR_PLAS */
			case 26:
				return 96 + 26; /* RF4_BR_WALL */
			case 27:
				return 96 + 27; /* RF4_BR_MANA */
			case 28:
				return 96 + 28; /* RF4_BA_NUKE */
			case 29:
				return 96 + 29; /* RF4_BR_NUKE */
			case 30:
				return 96 + 30; /* RF4_BA_CHAO */
			case 31:
				return 96 + 31; /* RF4_BR_DISI */
			case 32:
				return 128 + 0; /* RF5_BA_ACID */
			case 33:
				return 128 + 1; /* RF5_BA_ELEC */
			case 34:
				return 128 + 2; /* RF5_BA_FIRE */
			case 35:
				return 128 + 3; /* RF5_BA_COLD */
			case 36:
				return 128 + 4; /* RF5_BA_POIS */
			case 37:
				return 128 + 5; /* RF5_BA_NETH */
			case 38:
				return 128 + 6; /* RF5_BA_WATE */
			case 39:
				return 128 + 7; /* RF5_BA_MANA */
			case 40:
				return 128 + 8; /* RF5_BA_DARK */
			case 41:
				return 128 + 9; /* RF5_DRAIN_MANA */
			case 42:
				return 128 + 10; /* RF5_MIND_BLAST */
			case 43:
				return 128 + 11; /* RF5_BRAIN_SMASH */
			case 44:
				return 128 + 12; /* RF5_CAUSE_1 */
			case 45:
				return 128 + 13; /* RF5_CAUSE_2 */
			case 46:
				return 128 + 14; /* RF5_CAUSE_3 */
			case 47:
				return 128 + 15; /* RF5_CAUSE_4 */
			case 48:
				return 128 + 16; /* RF5_BO_ACID */
			case 49:
				return 128 + 17; /* RF5_BO_ELEC */
			case 50:
				return 128 + 18; /* RF5_BO_FIRE */
			case 51:
				return 128 + 19; /* RF5_BO_COLD */
			case 52:
				return 128 + 20; /* RF5_BO_POIS */
			case 53:
				return 128 + 21; /* RF5_BO_NETH */
			case 54:
				return 128 + 22; /* RF5_BO_WATE */
			case 55:
				return 128 + 23; /* RF5_BO_MANA */
			case 56:
				return 128 + 24; /* RF5_BO_PLAS */
			case 57:
				return 128 + 25; /* RF5_BO_ICEE */
			case 58:
				return 128 + 26; /* RF5_MISSILE */
			case 59:
				return 128 + 27; /* RF5_SCARE */
			case 60:
				return 128 + 28; /* RF5_BLIND */
			case 61:
				return 128 + 29; /* RF5_CONF */
			case 62:
				return 128 + 30; /* RF5_SLOW */
			case 63:
				return 128 + 31; /* RF5_HOLD */
			case 64:
				return 160 + 0; /* RF6_HASTE */
			case 65:
				return 160 + 1; /* RF6_HAND_DOOM */
			case 66:
				return 160 + 2; /* RF6_HEAL */
			case 67:
				return 160 + 3; /* RF6_S_ANIMALS */
			case 68:
				return 160 + 4; /* RF6_BLINK */
			case 69:
				return 160 + 5; /* RF6_TPORT */
			case 70:
				return 160 + 6; /* RF6_TELE_TO */
			case 71:
				return 160 + 7; /* RF6_TELE_AWAY */
			case 72:
				return 160 + 8; /* RF6_TELE_LEVEL */
			case 73:
				return 160 + 9; /* RF6_DARKNESS */
			case 74:
				return 160 + 10; /* RF6_TRAPS */
			case 75:
				return 160 + 11; /* RF6_FORGET */
			case 76:
				return 160 + 12; /* RF6_RAISE_DEAD */
			case 77:
				return 160 + 13; /* RF6_S_BUG */
			case 78:
				return 160 + 14; /* RF6_S_RNG */
			case 79:
				return 160 + 15; /* RF6_S_THUNDERLORD */
			case 80:
				return 160 + 16; /* RF6_S_KIN */
			case 81:
				return 160 + 17; /* RF6_S_HI_DEMON */
			case 82:
				return 160 + 18; /* RF6_S_MONSTER */
			case 83:
				return 160 + 19; /* RF6_S_MONSTERS */
			case 84:
				return 160 + 20; /* RF6_S_ANT */
			case 85:
				return 160 + 21; /* RF6_S_SPIDER */
			case 86:
				return 160 + 22; /* RF6_S_HOUND */
			case 87:
				return 160 + 23; /* RF6_S_HYDRA */
			case 88:
				return 160 + 24; /* RF6_S_ANGEL */
			case 89:
				return 160 + 25; /* RF6_S_DEMON */
			case 90:
				return 160 + 26; /* RF6_S_UNDEAD */
			case 91:
				return 160 + 27; /* RF6_S_DRAGON */
			case 92:
				return 160 + 28; /* RF6_S_HI_UNDEAD */
			case 93:
				return 160 + 29; /* RF6_S_HI_DRAGON */
			case 94:
				return 160 + 30; /* RF6_S_WRAITH */
			case 95:
				return 160 + 31; /* RF6_S_UNIQUE */
			case 96:
				return 32 + 13; /* 45 = RF2_ELDRITCH_HORROR */
			case 97:
				return 320 + 0; /* RF11_BR_NERV */
			case 98:
				return 320 + 1; /* RF11_BR_MIND */
			case 99:
				return 320 + 2; /* RF11_BR_ETHE */
			case 100:
				return 320 + 3; /* RF11_BR_AMEB */
			case 101:
				return 320 + 4; /* RF11_BR_RADI */
			case 102:
				return 320 + 5; /* RF11_BR_VENO */
			case 103:
				return 352 + 0; /* RF12_BA_METE */
			case 104:
				return 320 + 6; /* RF11_BR_WATE */
			case 105:
				return 320 + 7; /* RF11_BR_ICEE */
			case 106:
				return 320 + 8; /* RF11_BOULDER */
			case 107:
				return 384 + 0; /* RF13_S_MOLD */
			case 108:
				return 384 + 1; /* RF13_S_BAT */
			case 109:
				return 384 + 2; /* RF13_S_QUYLTHULG */
			case 110:
				return 384 + 3; /* RF13_S_VORTEX */
			case 111:
				return 384 + 4; /* RF13_S_TREASURE */
			case 112:
				return 384 + 5; /* RF13_S_IMMOBILE */
			case 113:
				return 384 + 6; /* RF13_S_PEOPLE */
			case 114:
				return 384 + 7; /* RF13_S_ELEMENTAL */
			case 115:
				return 384 + 8; /* RF13_S_SNAKE */
			case 116:
				return 384 + 9; /* RF13_S_ELDRITCH */
			case 117:
				return 384 + 10; /* RF13_S_CAT */
			case 118:
				return 384 + 11; /* RF13_S_RAT */
			case 119:
				return 384 + 12; /* RF13_S_WORM */
			case 120:
				return 384 + 13; /* RF13_S_CLOTHES */
			case 121:
				return 384 + 14; /* RF13_S_HYBRID */
			case 122:
				return 384 + 15; /* RF13_S_BEETLE */
			case 123:
				return 384 + 16; /* RF13_S_HORDE */
			case 124:
				return 384 + 17; /* RF13_S_GIANT */
			case 125:
				return 384 + 18; /* RF13_S_SEXY_GIRL */
			case 126:
				return 384 + 19; /* RF13_S_TROLL */
			case 127:
				return 384 + 20; /* RF13_S_ORC */
			case 128:
				return 384 + 21; /* RF13_S_MAN */
			case 129:
				return 384 + 22; /* RF13_S_WOMAN */
			case 130:
				return 384 + 23; /* RF13_S_BREEDER */
			case 131:
				return 384 + 24; /* RF13_S_GOLEM */
			case 132:
				return 384 + 25; /* RF13_S_BIRD */
			case 133:
				return 384 + 26; /* RF13_S_INSECT */
			case 134:
				return 384 + 27; /* RF13_S_OGRE */
			case 135:
				return 384 + 28; /* RF13_S_LIZARD */
			case 136:
				return 384 + 29; /* RF13_S_HULK */
			case 137:
				return 384 + 30; /* RF13_S_MONKEY */
			case 138:
				return 384 + 31; /* RF13_S_EYE */
			case 139:
				return 416 + 0; /* RF14_S_JELLY */
			case 140:
				return 416 + 1; /* RF14_S_KOBOLD */
			case 141:
				return 416 + 2; /* RF14_S_QUADRUPED */
			case 142:
				return 416 + 3; /* RF14_S_YEEK */
			case 143:
				return 416 + 4; /* RF14_S_SUMMONER */
			case 144:
				return 416 + 5; /* RF14_S_RANDOM */
			case 145:
				return 320 + 9; /* RF11_PERFUME */
		}
	}

	/* Stupid monsters choose randomly */
	if (r_ptr->flags2 & (RF2_STUPID))
	{
		/* Pick at random */
		return (spells[rand_int(num)]);
	}

	/* Categorize spells */
	for (i = 0; i < num; i++)
	{
		/* Escape spell? */
		if (spell_escape(spells[i])) escape[escape_num++] = spells[i];

		/* Attack spell? */
		if (spell_attack(spells[i])) attack[attack_num++] = spells[i];

		/* Summon spell? */
		if (spell_summon(spells[i])) summon[summon_num++] = spells[i];

		/* Tactical spell? */
		if (spell_tactic(spells[i])) tactic[tactic_num++] = spells[i];

		/* Annoyance spell? */
		if (spell_annoy(spells[i])) annoy[annoy_num++] = spells[i];

		/* Haste spell? */
		if (spell_haste(spells[i])) haste[haste_num++] = spells[i];

		/* Heal spell? */
		if (spell_heal(spells[i])) heal[heal_num++] = spells[i];
	}

	/*** Try to pick an appropriate spell type ***/

	/* Hurt badly or afraid, attempt to flee */
	if ((m_ptr->hp < m_ptr->maxhp / 3) || m_ptr->monfear)
	{
		/* Choose escape spell if possible */
		if (escape_num) return (escape[rand_int(escape_num)]);
	}

	/* Still hurt badly, couldn't flee, attempt to heal */
	if (m_ptr->hp < m_ptr->maxhp / 3)
	{
		/* Choose heal spell if possible */
		if (heal_num) return (heal[rand_int(heal_num)]);
	}

	/* Player is close and we have attack spells, blink away */
	if ((distance(p_ptr->py, p_ptr->px, m_ptr->fy, m_ptr->fx) < 4) && attack_num && (rand_int(100) < 75))
	{
		/* Choose tactical spell */
		if (tactic_num) return (tactic[rand_int(tactic_num)]);
	}

	/* We're hurt (not badly), try to heal */
	if ((m_ptr->hp < m_ptr->maxhp * 3 / 4) && (rand_int(100) < 75))
	{
		/* Choose heal spell if possible */
		if (heal_num) return (heal[rand_int(heal_num)]);
	}

	/* Summon if possible (sometimes) */
	if (summon_num && (rand_int(100) < 50))
	{
		/* Choose summon spell */
		return (summon[rand_int(summon_num)]);
	}

	/* Attack spell (most of the time) */
	if (attack_num && (rand_int(100) < 85))
	{
		/* Choose attack spell */
		return (attack[rand_int(attack_num)]);
	}

	/* Try another tactical spell (sometimes) */
	if (tactic_num && (rand_int(100) < 50))
	{
		/* Choose tactic spell */
		return (tactic[rand_int(tactic_num)]);
	}

	/* Haste self if we aren't already somewhat hasted (rarely) */
	if (haste_num && (rand_int(100) < (20 + m_ptr->speed - m_ptr->mspeed)))
	{
		/* Choose haste spell */
		return (haste[rand_int(haste_num)]);
	}

	/* Annoy player (most of the time) */
	if (annoy_num && (rand_int(100) < 85))
	{
		/* Choose annoyance spell */
		return (annoy[rand_int(annoy_num)]);
	}

	/* Choose no spell */
	return (0);
}


/*
 * Cast a breath (or ball) attack at the player
 * Pass over any monsters that may be in the way
 * Affect grids, objects, monsters, and the player
 */
static void breath(int m_idx, int typ, int dam_hp, int rad)
{
	int flg = PROJECT_GRID | PROJECT_ITEM | PROJECT_KILL;

	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	/* Determine the radius of the blast */
	if (rad < 1) rad = (r_ptr->flags2 & (RF2_POWERFUL)) ? 3 : 2;

	/* Target the player with a ball attack */
	(void)project(m_idx, rad, p_ptr->py, p_ptr->px, dam_hp, typ, flg);
}


/*
 * Monster casts a breath (or ball) attack at another monster.
 * Pass over any monsters that may be in the way
 * Affect grids, objects, monsters, and the player
 */
static void monst_breath_monst(int m_idx, int y, int x, int typ, int dam_hp, int rad)
{
	int flg = PROJECT_GRID | PROJECT_ITEM | PROJECT_KILL;

	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	/* Determine the radius of the blast */
	if (rad < 1) rad = (r_ptr->flags2 & (RF2_POWERFUL)) ? 3 : 2;

	(void)project(m_idx, rad, y, x, dam_hp, typ, flg);
}


/*
 * Monster casts a bolt at another monster
 * Stop if we hit a monster
 * Affect monsters and the player
 */
static void monst_bolt_monst(int m_idx, int y, int x, int typ, int dam_hp)
{
	int flg = PROJECT_STOP | PROJECT_KILL;

	(void)project(m_idx, 0, y, x, dam_hp, typ, flg);
}


void monster_msg(cptr fmt, ...)
{
	va_list vp;

	char buf[1024];

	/* Begin the Varargs Stuff */
	va_start(vp, fmt);

	/* Format the args, save the length */
	(void)vstrnfmt(buf, 1024, fmt, vp);

	/* End the Varargs Stuff */
	va_end(vp);

	/* Display */
	if (disturb_other)
		msg_print(buf);
	else
	{
		message_add(MESSAGE_MSG, buf, TERM_WHITE);
		p_ptr->window |= PW_MESSAGE;
	}
}

void cmonster_msg(char a, cptr fmt, ...)
{
	va_list vp;

	char buf[1024];

	/* Begin the Varargs Stuff */
	va_start(vp, fmt);

	/* Format the args, save the length */
	(void)vstrnfmt(buf, 1024, fmt, vp);

	/* End the Varargs Stuff */
	va_end(vp);

	/* Display */
	if (disturb_other)
		cmsg_print(a, buf);
	else
	{
		message_add(MESSAGE_MSG, buf, a);
		p_ptr->window |= PW_MESSAGE;
	}
}


/*
 * Monster tries to 'cast a spell' (or breath, etc)
 * at another monster.
 */
int monst_spell_monst_spell = -1;
static bool monst_spell_monst(int m_idx)
{
	int y = 0, x = 0;
	int i = 1, k, t_idx;
	int chance, thrown_spell, count = 0;
	int spell[256], num = 0;
	char m_name[80], t_name[80];
	char m_poss[80];
	char ddesc[80];
	int rlev;                                /* monster level */
	monster_type *m_ptr = &m_list[m_idx];    /* Attacker */
	monster_race *r_ptr = race_inf(m_ptr);
	monster_type *t_ptr;                     /* Putative target */
	monster_race *tr_ptr;
	u32b f4, f5, f6, f11, f12, f13, f14;     /* racial spell flags */
	bool direct = TRUE;
	bool wake_up = FALSE;

	/* Extract the blind-ness */
	bool blind = (p_ptr->blind ? TRUE : FALSE);

	int breathmax = 1600;

	/* Extract the "see-able-ness" */
	bool seen = (!blind && m_ptr->ml);

	bool see_m;
	bool see_t;
	bool see_either;
	bool see_both;

	bool friendly = FALSE;

	if (is_friend(m_ptr) > 0) friendly = TRUE;

	/* summoner player characters are too cheesy, let their pets at least cast much less often --Amy */
	if (friendly && (rand_int(100) > 9)) return (FALSE);

	/* Cannot cast spells when confused */
	if (m_ptr->confused) return (FALSE);

	/* Hack -- Extract the spell probability */
	chance = (r_ptr->freq_inate + r_ptr->freq_spell) / 2;

	/* Not allowed to cast spells */
	if ((!chance) && (monst_spell_monst_spell == -1)) return (FALSE);

	if ((rand_int(100) >= chance) && (monst_spell_monst_spell == -1)) return (FALSE);

	/* Target location */
	if (m_ptr->target > -1)
	{
		if (m_ptr->target > 0)
		{
			i = m_ptr->target;
		}
		else return FALSE;
	}
	else return FALSE;


	{
		t_idx = i;
		t_ptr = &m_list[t_idx];
		tr_ptr = race_inf(t_ptr);

		/* Hack -- no fighting >100 squares from player; elongation does not affect this (not a bug) --Amy */
		if (t_ptr->cdis > MAX_RANGE_MONST) return FALSE;

		/* Monster must be projectable */
		if (!projectable_monst(m_ptr->fy, m_ptr->fx, t_ptr->fy, t_ptr->fx)) return FALSE;

		/* OK -- we-ve got a target */
		y = t_ptr->fy;
		x = t_ptr->fx;

		/* Extract the monster level */
		rlev = ((m_ptr->level >= 1) ? m_ptr->level : 1);

		if (!p_ptr->nastytrap143) {
			if (breathmax > (rlev * 12)) breathmax = (rlev * 12);
		}

		/* Extract the racial spell flags */
		f4 = r_ptr->flags4;
		f5 = r_ptr->flags5;
		f6 = r_ptr->flags6;
		f11 = r_ptr->flags11;
		f12 = r_ptr->flags12;
		f13 = r_ptr->flags13;
		f14 = r_ptr->flags14;

		/* Hack -- allow "desperate" spells */
		if ((r_ptr->flags2 & (RF2_SMART)) &&
		                (m_ptr->hp < m_ptr->maxhp / 10) &&
		                (rand_int(100) < 50))
		{
			/* Require intelligent spells */
			f4 &= (RF4_INT_MASK);
			f5 &= (RF5_INT_MASK);
			f6 &= (RF6_INT_MASK);
			f13 &= (RF13_INT_MASK);
			f14 &= (RF14_INT_MASK);

			/* No spells left */
			if ((!f4 && !f5 && !f6 && !f11 && !f12 && !f13 && !f14) && (monst_spell_monst_spell == -1)) return (FALSE);
		}

		/* Extract the "inate" spells (RF4) */
		for (k = 0; k < 32; k++)
		{
			if (f4 & (1L << k)) spell[num++] = k + 32 * 3;
		}

		/* Extract the "normal" spells (RF5) */
		for (k = 0; k < 32; k++)
		{
			if (f5 & (1L << k)) spell[num++] = k + 32 * 4;
		}

		/* Extract the "bizarre" spells (RF6) */
		for (k = 0; k < 32; k++)
		{
			if (f6 & (1L << k)) spell[num++] = k + 32 * 5;
		}

		/* Extract even more spells (RF11) */
		for (k = 0; k < 32; k++)
		{
			if (f11 & (1L << k)) spell[num++] = k + 32 * 10;
		}

		/* Extract even more spells (RF12) */
		for (k = 0; k < 32; k++)
		{
			if (f12 & (1L << k)) spell[num++] = k + 32 * 11;
		}

		/* Extract even more spells (RF13) */
		for (k = 0; k < 32; k++)
		{
			if (f13 & (1L << k)) spell[num++] = k + 32 * 12;
		}

		/* Extract even more spells (RF14) */
		for (k = 0; k < 32; k++)
		{
			if (f14 & (1L << k)) spell[num++] = k + 32 * 13;
		}

		/* No spells left */
		if (!num) return (FALSE);

		/* Stop if player is dead or gone */
		if (!alive || death) return (FALSE);

		/* Handle "leaving" */
		if (p_ptr->leaving) return (FALSE);

		/* Get the monster name (or "it") */
		monster_desc(m_name, m_ptr, 0x00);

		/* Get the monster possessive ("his"/"her"/"its") */
		monster_desc(m_poss, m_ptr, 0x22);

		/* Get the target's name (or "it") */
		monster_desc(t_name, t_ptr, 0x00);

		/* Hack -- Get the "died from" name */
		monster_desc(ddesc, m_ptr, 0x88);

		/* Choose a spell to cast */
		thrown_spell = spell[rand_int(num)];

		/* Force a spell ? */
		if (monst_spell_monst_spell > -1)
		{
			thrown_spell = monst_spell_monst_spell;
			monst_spell_monst_spell = -1;
		}

		see_m = seen;
		see_t = (!blind && t_ptr->ml);
		see_either = (see_m || see_t);
		see_both = (see_m && see_t);

		switch (thrown_spell)
		{
			/* RF4_SHRIEK */
		case 96 + 0:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_m) monster_msg("You hear a shriek.");
				else monster_msg("%^s shrieks at %s.", m_name, t_name);
#if 0
				aggravate_monsters(m_idx);
#endif
				wake_up = TRUE;
				break;
			}

			/* RF4_MULTIPLY */
		case 96 + 1:
			{
				break;
			}

			/* RF4_S_ANIMAL */
		case 96 + 2:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons an animal!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_ANIMAL, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_ANIMAL);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF4_ROCKET */
		case 96 + 3:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear an explosion!");
				else if (blind) monster_msg("%^s shoots something.", m_name);
				else monster_msg("%^s fires a rocket at %s.", m_name, t_name);

				monst_breath_monst(m_idx, y, x, GF_ROCKET, breathdamage, 2);

				break;
			}

			/* RF4_ARROW_1 */
		case 96 + 4:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear a strange noise.");
				else if (blind) monster_msg("%^s makes a strange noise.", m_name);
				else monster_msg("%^s fires an arrow at %s.", m_name, t_name);
				sound(SOUND_SHOOT);
				monst_bolt_monst(m_idx, y, x, GF_ARROW, (damroll(1, 6) + (rlev / 20)) );
				break;
			}

			/* RF4_ARROW_2 */
		case 96 + 5:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear a strange noise.");
				else if (blind) monster_msg("%^s makes a strange noise.", m_name);
				else monster_msg("%^s fires an arrow at %s.", m_name, t_name);
				sound(SOUND_SHOOT);
				monst_bolt_monst(m_idx, y, x, GF_ARROW, (damroll(3, 6) + (rlev / 15)) );
				break;
			}

			/* RF4_ARROW_3 */
		case 96 + 6:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);

				if (!see_either) monster_msg("You hear a strange noise.");
				else if (blind) monster_msg("%^s makes a strange noise.", m_name);
				else monster_msg("%^s fires a missile at %s.", m_name, t_name);
				sound(SOUND_SHOOT);
				monst_bolt_monst(m_idx, y, x, GF_ARROW, (damroll(5, 6) + (rlev / 10)) );
				break;
			}

			/* RF4_ARROW_4 */
		case 96 + 7:
			{
				if (!see_either) monster_msg("You hear a strange noise.");
				else if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind) monster_msg("%^s makes a strange noise.", m_name);
				else monster_msg("%^s fires a missile at %s.", m_name, t_name);
				sound(SOUND_SHOOT);
				monst_bolt_monst(m_idx, y, x, GF_ARROW, (damroll(7, 6) + (rlev / 5)) );
				break;
			}

			/* RF4_BR_ACID */
		case 96 + 8:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes acid at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_ACID, breathdamage, 0);

				break;
			}

			/* RF4_BR_ELEC */
		case 96 + 9:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes lightning at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_ELEC, breathdamage, 0);

				break;
			}

			/* RF4_BR_FIRE */
		case 96 + 10:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes fire at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_FIRE, breathdamage, 0);

				break;
			}

			/* RF4_BR_COLD */
		case 96 + 11:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes frost at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_COLD, breathdamage, 0);

				break;
			}

			/* RF4_BR_POIS */
		case 96 + 12:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes gas at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_POIS, breathdamage, 0);

				break;
			}

			/* RF4_BR_NETH */
		case 96 + 13:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 550) breathdamage = 550;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 550) breathdamage = 550;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes nether at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_NETHER, breathdamage, 0);

				break;
			}

			/* RF4_BR_LITE */
		case 96 + 14:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes light at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_LITE, breathdamage, 0);

				break;
			}

			/* RF4_BR_DARK */
		case 96 + 15:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes darkness at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_DARK, breathdamage, 0);

				break;
			}

			/* RF4_BR_CONF */
		case 96 + 16:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes confusion at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_CONFUSION, breathdamage, 0);

				break;
			}

			/* RF4_BR_SOUN */
		case 96 + 17:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes sound at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_SOUND, breathdamage, 0);

				break;
			}

			/* RF4_BR_CHAO */
		case 96 + 18:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 600) breathdamage = 600;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 600) breathdamage = 600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes chaos at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_CHAOS, breathdamage, 0);

				break;
			}

			/* RF4_BR_DISE */
		case 96 + 19:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes disenchantment at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_DISENCHANT, breathdamage, 0);

				break;
			}

			/* RF4_BR_NEXU */
		case 96 + 20:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes nexus at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_NEXUS, breathdamage, 0);

				break;
			}

			/* RF4_BR_TIME */
		case 96 + 21:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes time at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_TIME, breathdamage, 0);

				break;
			}

			/* RF4_BR_INER */
		case 96 + 22:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes inertia at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_INERTIA, breathdamage, 0);

				break;
			}

			/* RF4_BR_GRAV */
		case 96 + 23:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes gravity at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_GRAVITY, breathdamage, 0);

				break;
			}

			/* RF4_BR_SHAR */
		case 96 + 24:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes shards at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_SHARDS, breathdamage, 0);

				break;
			}

			/* RF4_BR_PLAS */
		case 96 + 25:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes plasma at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_PLASMA, breathdamage, 0);

				break;
			}

			/* RF4_BR_WALL */
		case 96 + 26:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes force at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_FORCE, breathdamage, 0);

				break;
			}

			/* RF4_BR_MANA */
		case 96 + 27:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes magical energy at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_MANA, breathdamage, 0);

				break;
			}

			/* RF4_BA_NUKE */
		case 96 + 28:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear someone mumble.");
				else if (blind) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a ball of radiation at %s.", m_name, t_name);
				sound(SOUND_BREATH);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_NUKE,
				                   (rlev + damroll(10, 6)), 2);
				} else {
					monst_breath_monst(m_idx, y, x, GF_NUKE,
				                   (rlev + damroll(2, 6)), 2);
				}
				break;
			}

			/* RF4_BR_NUKE */
		case 96 + 29:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes toxic waste at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_NUKE, breathdamage, 0);

				break;
			}

			/* RF4_BA_CHAO */
		case 96 + 30:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear someone mumble frighteningly.");
				else if (blind) monster_msg("%^s mumbles frighteningly.", m_name);
				else monster_msg("%^s invokes a raw Chaos upon %s.", m_name, t_name);
				sound(SOUND_BREATH);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_CHAOS,
				                   (rlev * 2) + damroll(10, 10), 4);
				} else {
					monst_breath_monst(m_idx, y, x, GF_CHAOS,
				                   (rlev * 2) + damroll(2, 10), 4);
				}
				break;
			}

			/* RF4_BR_DISI -> Breathe Disintegration */
		case 96 + 31:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes disintegration at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_DISINTEGRATE, breathdamage, 0);

				break;
			}

			/* RF5_BA_ACID */
		case 128 + 0:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else if (blind) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts an acid ball at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_ACID, randint(rlev * 3) + 15, 2);
				} else {
					monst_breath_monst(m_idx, y, x, GF_ACID, randint(rlev * 3) + 3, 2);
				}
				break;
			}

			/* RF5_BA_ELEC */
		case 128 + 1:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else
					if (blind) monster_msg("%^s mumbles.", m_name);
					else monster_msg("%^s casts a lightning ball at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_ELEC, randint(rlev * 3 / 2) + 8, 2);
				} else {
					monst_breath_monst(m_idx, y, x, GF_ELEC, randint(rlev * 3 / 2) + 2, 2);
				}
				break;
			}

			/* RF5_BA_FIRE */
		case 128 + 2:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else
					if (blind) monster_msg("%^s mumbles.", m_name);
					else monster_msg("%^s casts a fire ball at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_FIRE, randint(rlev * 7 / 2) + 10, 2);
				} else {
					monst_breath_monst(m_idx, y, x, GF_FIRE, randint(rlev * 7 / 2) + 2, 2);
				}
				break;
			}

			/* RF5_BA_COLD */
		case 128 + 3:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else
					if (blind) monster_msg("%^s mumbles.", m_name);
					else monster_msg("%^s casts a frost ball at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_COLD, randint(rlev * 3 / 2) + 10, 2);
				} else {
					monst_breath_monst(m_idx, y, x, GF_COLD, randint(rlev * 3 / 2) + 2, 2);
				}
				break;
			}

			/* RF5_BA_POIS */
		case 128 + 4:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else
					if (blind) monster_msg("%^s mumbles.", m_name);
					else monster_msg("%^s casts a stinking cloud at %s.", m_name, t_name);
				monst_breath_monst(m_idx, y, x, GF_POIS, damroll(12, 2), 2);
				break;
			}

			/* RF5_BA_NETH */
		case 128 + 5:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else
					if (blind) monster_msg("%^s mumbles.", m_name);
					else monster_msg("%^s casts a nether ball at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_NETHER, (50 + damroll(10, 10) + rlev), 2);
				} else {
					monst_breath_monst(m_idx, y, x, GF_NETHER, (10 + damroll(2, 10) + rlev), 2);
				}
				break;
			}

			/* RF5_BA_WATE */
		case 128 + 6:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble.");
				else
					if (blind) monster_msg("%^s mumbles.", m_name);
					else monster_msg("%^s gestures fluidly at %s.", m_name, t_name);
				monster_msg("%^s is engulfed in a whirlpool.", t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_WATER, randint(rlev * 5 / 2) + 50, 4);
				} else {
					monst_breath_monst(m_idx, y, x, GF_WATER, randint(rlev * 5 / 2) + 10, 4);
				}
				break;
			}

			/* RF5_BA_MANA */
		case 128 + 7:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble powerfully.");
				else
					if (blind) monster_msg("%^s mumbles powerfully.", m_name);
					else monster_msg("%^s invokes a mana storm upon %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_MANA, (rlev * 5) + damroll(10, 10), 4);
				} else {
					monst_breath_monst(m_idx, y, x, GF_MANA, (rlev * 5) + damroll(2, 10), 4);
				}
				break;
			}

			/* RF5_BA_DARK */
		case 128 + 8:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg ("You hear someone mumble powerfully.");
				else
					if (blind) monster_msg("%^s mumbles powerfully.", m_name);
					else monster_msg("%^s invokes a darkness storm upon %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_DARK, (rlev * 5) + damroll(10, 10), 4);
				} else {
					monst_breath_monst(m_idx, y, x, GF_DARK, (rlev * 5) + damroll(2, 10), 4);
				}
				break;
			}

			/* RF5_DRAIN_MANA */
		case 128 + 9:
			{
				/* Attack power */
				int r1 = (randint(rlev) / 2) + 1;

				if (see_m)
				{
					/* Basic message */
					monster_msg("%^s draws psychic energy from %s.", m_name, t_name);
				}

				/* Heal the monster */
				if (m_ptr->hp < m_ptr->maxhp)
				{
					if (!(tr_ptr->flags4 || tr_ptr->flags5 || tr_ptr->flags6 || tr_ptr->flags11 || tr_ptr->flags12 || tr_ptr->flags13 || tr_ptr->flags14))
					{
						if (see_both)
							monster_msg("%^s is unaffected!", t_name);
					}
					else
					{
						/* Heal */
						m_ptr->hp += (6 * r1);
						if (m_ptr->hp > m_ptr->maxhp) m_ptr->hp = m_ptr->maxhp;

						/* Redraw (later) if needed */
						if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);

						/* Special message */
						if (seen)
						{
							monster_msg("%^s appears healthier.", m_name);
						}
					}
				}

				wake_up = TRUE;
				break;
			}

			/* RF5_MIND_BLAST */
		case 128 + 10:
			{
				if (!direct) break;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);

				if (!seen)
				{
					/* */
				}
				else
				{
					monster_msg("%^s gazes intently at %s.", m_name, t_name);
				}

				/* Attempt a saving throw */
				if ((tr_ptr->flags1 & (RF1_UNIQUE)) ||
				                (tr_ptr->flags3 & (RF3_NO_CONF)) ||
				                (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10))
				{
					/* Memorize a flag */
					if (tr_ptr->flags3 & (RF3_NO_CONF))
					{
						if (seen) tr_ptr->r_flags3 |= (RF3_NO_CONF);
					}

					/* No obvious effect */
					if (see_t)
					{
						monster_msg("%^s is unaffected!", t_name);
					}
				}
				else
				{
					bool fear;
					monster_msg("%^s is blasted by psionic energy.", t_name);
					t_ptr->confused += rand_int(4) + 4;

					mon_take_hit_mon(m_idx, t_idx, damroll(8, 8), &fear, " collapses, a mindless husk.");
				}

				wake_up = TRUE;
				break;
			}

			/* RF5_BRAIN_SMASH */
		case 128 + 11:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!seen)
				{
					/* */
				}
				else
				{
					monster_msg("%^s gazes intently at %s.", m_name, t_name);
				}

				/* Attempt a saving throw */
				if ((tr_ptr->flags1 & (RF1_UNIQUE)) ||
				                (tr_ptr->flags3 & (RF3_NO_CONF)) ||
				                (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10))
				{
					/* Memorize a flag */
					if (tr_ptr->flags3 & (RF3_NO_CONF))
					{
						if (seen) tr_ptr->r_flags3 |= (RF3_NO_CONF);
					}
					/* No obvious effect */
					if (see_t)
					{
						monster_msg("%^s is unaffected!", t_name);
					}
				}
				else
				{
					bool fear;
					if (see_t)
					{
						monster_msg("%^s is blasted by psionic energy.", t_name);
					}
					t_ptr->confused += rand_int(4) + 4;
					t_ptr->mspeed -= rand_int(4) + 4;
					t_ptr->stunned += rand_int(4) + 4;
					mon_take_hit_mon(m_idx, t_idx, damroll(12, 15), &fear, " collapses, a mindless husk.");
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_CAUSE_1 */
		case 128 + 12:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s points at %s and curses.", m_name, t_name);
				if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{

					if (see_t) monster_msg("%^s resists!", t_name);
				}
				else
				{
					bool fear;
					mon_take_hit_mon(m_idx, t_idx, damroll(3, 8), &fear, " is destroyed.");
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_CAUSE_2 */
		case 128 + 13:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s points at %s and curses horribly.", m_name, t_name);
				if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s resists!", t_name);
				}
				else
				{
					bool fear;
					mon_take_hit_mon(m_idx, t_idx, damroll(8, 8), &fear, " is destroyed.");
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_CAUSE_3 */
		case 128 + 14:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s points at %s, incanting terribly!", m_name, t_name);
				if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s resists!", t_name);
				}
				else
				{
					bool fear;
					mon_take_hit_mon(m_idx, t_idx, damroll(10, 15), &fear, " is destroyed.");
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_CAUSE_4 */
		case 128 + 15:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s points at %s, screaming the word 'DIE!'", m_name, t_name);
				if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s resists!", t_name);
				}
				else
				{
					bool fear;
					mon_take_hit_mon(m_idx, t_idx, damroll(15, 15), &fear, " is destroyed.");
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_BO_ACID */
		case 128 + 16:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts an acid bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_ACID,
				                 damroll(7, 8) + (rlev / 3));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_ACID,
				                 damroll(2, 8) + (rlev / 3));
				}
				break;
			}

			/* RF5_BO_ELEC */
		case 128 + 17:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a lightning bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_ELEC,
				                 damroll(4, 8) + (rlev / 3));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_ELEC,
				                 damroll(1, 8) + (rlev / 3));
				}
				break;
			}

			/* RF5_BO_FIRE */
		case 128 + 18:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a fire bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_FIRE,
				                 damroll(9, 8) + (rlev / 3));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_FIRE,
				                 damroll(2, 8) + (rlev / 3));
				}
				break;
			}

			/* RF5_BO_COLD */
		case 128 + 19:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a frost bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_COLD,
				                 damroll(6, 8) + (rlev / 3));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_COLD,
				                 damroll(2, 8) + (rlev / 3));
				}
				break;
			}

			/* RF5_BO_POIS */
		case 128 + 20:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a poison bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_POIS,
				                 damroll(5, 8) + (rlev / 3));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_POIS,
				                 damroll(1, 8) + (rlev / 3));
				}
				break;
			}

			/* RF5_BO_NETH */
		case 128 + 21:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a nether bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_NETHER,
				                 30 + damroll(5, 5) + (rlev * 3) / 2);
				} else {
					monst_bolt_monst(m_idx, y, x, GF_NETHER,
				                 6 + damroll(1, 5) + (rlev * 3) / 2);
				}
				break;
			}

			/* RF5_BO_WATE */
		case 128 + 22:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a water bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_WATER,
				                 damroll(10, 10) + (rlev));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_WATER,
				                 damroll(2, 10) + (rlev));
				}
				break;
			}

			/* RF5_BO_MANA */
		case 128 + 23:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a mana bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_MANA,
				                 randint(rlev * 7 / 2) + 50);
				} else {
					monst_bolt_monst(m_idx, y, x, GF_MANA,
				                 randint(rlev * 7 / 2) + 10);
				}
				break;
			}

			/* RF5_BO_PLAS */
		case 128 + 24:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a plasma bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_PLASMA,
				                 10 + damroll(8, 7) + (rlev));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_PLASMA,
				                 2 + damroll(2, 7) + (rlev));
				}
				break;
			}

			/* RF5_BO_ICEE */
		case 128 + 25:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts an ice bolt at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_ICE,
				                 damroll(6, 6) + (rlev));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_ICE,
				                 damroll(2, 6) + (rlev));
				}
				break;
			}

			/* RF5_MISSILE */
		case 128 + 26:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a magic missile at %s.", m_name, t_name);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_MISSILE,
				                 damroll(2, 6) + (rlev / 3));
				} else {
					monst_bolt_monst(m_idx, y, x, GF_MISSILE,
				                 damroll(1, 6) + (rlev / 3));
				}
				break;
			}

			/* RF5_SCARE */
		case 128 + 27:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles, and you hear scary noises.", m_name);
				else monster_msg("%^s casts a fearful illusion at %s.", m_name, t_name);
				if (tr_ptr->flags3 & RF3_NO_FEAR)
				{
					if (see_t) monster_msg("%^s refuses to be frightened.", t_name);
				}
				else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s refuses to be frightened.", t_name);
				}
				else
				{
					if (!(t_ptr->monfear) && see_t) monster_msg("%^s flees in terror!", t_name);
					t_ptr->monfear += rand_int(4) + 4;
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_BLIND */
		case 128 + 28:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s casts a spell, burning %s%s eyes.", m_name, t_name,
					                 (!strcmp(t_name, "it") ? "s" : "'s"));
				if (tr_ptr->flags3 & RF3_NO_CONF)  /* Simulate blindness with confusion */
				{
					if (see_t) monster_msg("%^s is unaffected.", t_name);
				}
				else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s is unaffected.", t_name);
				}
				else
				{
					if (see_t) monster_msg("%^s is blinded!", t_name);
					t_ptr->confused += 12 + (byte)rand_int(4);
				}
				wake_up = TRUE;
				break;

			}

			/* RF5_CONF */
		case 128 + 29:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles, and you hear puzzling noises.", m_name);
				else monster_msg("%^s creates a mesmerising illusion in front of %s.", m_name, t_name);
				if (tr_ptr->flags3 & RF3_NO_CONF)
				{
					if (see_t) monster_msg("%^s disbelieves the feeble spell.", t_name);
				}
				else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s disbelieves the feeble spell.", t_name);
				}
				else
				{
					if (see_t) monster_msg("%^s seems confused.", t_name);
					t_ptr->confused += 12 + (byte)rand_int(4);
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_SLOW */
		case 128 + 30:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!blind && see_either) monster_msg("%^s drains power from %s%s muscles.", m_name, t_name,
					                                      (!strcmp(t_name, "it") ? "s" : "'s"));
				if (tr_ptr->flags1 & RF1_UNIQUE)
				{
					if (see_t) monster_msg("%^s is unaffected.", t_name);
				}
				else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s is unaffected.", t_name);
				}
				else
				{
					t_ptr->mspeed -= 10;
					if (see_t) monster_msg("%^s starts moving slower.", t_name);
				}
				wake_up = TRUE;
				break;
			}

			/* RF5_HOLD */
		case 128 + 31:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!blind && see_m) monster_msg("%^s stares intently at %s.", m_name, t_name);
				if ((tr_ptr->flags1 & RF1_UNIQUE) ||
				                (tr_ptr->flags3 & RF3_NO_STUN))
				{
					if (see_t) monster_msg("%^s is unaffected.", t_name);
				}
				else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
				{
					if (see_t) monster_msg("%^s is unaffected.", t_name);
				}
				else
				{
					t_ptr->stunned += randint(4) + 4;
					if (see_t) monster_msg("%^s is paralyzed!", t_name);
				}
				wake_up = TRUE;
				break;
			}


			/* RF6_HASTE */
		case 160 + 0:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m)
				{
					monster_msg("%^s mumbles.", m_name);
				}
				else
				{
					monster_msg("%^s concentrates on %s body.", m_name, m_poss);
				}

				/* Allow quick speed increases to base+10 */
				if (m_ptr->mspeed < m_ptr->speed + 10)
				{
					if (see_m) monster_msg("%^s starts moving faster.", m_name);
					m_ptr->mspeed += 10;
				}

				/* Allow small speed increases to base+20 */
				else if (m_ptr->mspeed < m_ptr->speed + 20)
				{
					if (see_m) monster_msg("%^s starts moving faster.", m_name);
					m_ptr->mspeed += 2;
				}

				break;
			}

			/* RF6_HAND_DOOM */
		case 160 + 1:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_m) monster_msg("You hear someone invoke the Hand of Doom!");
				else if (!blind) monster_msg("%^s invokes the Hand of Doom on %s.", m_name, t_name);
				else
					monster_msg ("You hear someone invoke the Hand of Doom!");
				if (tr_ptr->flags1 & RF1_UNIQUE)
				{
					if (!blind && see_t) monster_msg("^%s is unaffected!", t_name);
				}
				else
				{
					if (((m_ptr->level) + randint(20)) >
					                ((t_ptr->level) + 10 + randint(20)))
					{
						t_ptr->hp = t_ptr->hp
						            - (((s32b) ((65 + randint(25)) * (t_ptr->hp))) / 100);
						if (t_ptr->hp < 1) t_ptr->hp = 1;
					}
					else
					{
						if (see_t) monster_msg("%^s resists!", t_name);
					}
				}

				wake_up = TRUE;
				break;
			}

			/* RF6_HEAL */
		case 160 + 2:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);

				/* Message */
				if (blind || !see_m)
				{
					monster_msg("%^s mumbles.", m_name);
				}
				else
				{
					monster_msg("%^s concentrates on %s wounds.", m_name, m_poss);
				}

				/* Heal some */
				m_ptr->hp += (rlev * 6);

				/* Fully healed */
				if (m_ptr->hp >= m_ptr->maxhp)
				{
					/* Fully healed */
					m_ptr->hp = m_ptr->maxhp;

					/* Message */
					if (seen)
					{
						monster_msg("%^s looks completely healed!", m_name);
					}
					else
					{
						monster_msg("%^s sounds completely healed!", m_name);
					}
				}

				/* Partially healed */
				else
				{
					/* Message */
					if (seen)
					{
						monster_msg("%^s looks healthier.", m_name);
					}
					else
					{
						monster_msg("%^s sounds healthier.", m_name);
					}
				}

				/* Redraw (later) if needed */
				if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);

				/* Cancel fear */
				if (m_ptr->monfear)
				{
					/* Cancel fear */
					m_ptr->monfear = 0;

					/* Message */
					if (see_m) monster_msg("%^s recovers %s courage.", m_name, m_poss);
				}

				break;
			}

			/* RF6_S_ANIMALS */
		case 160 + 3:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons some animals!", m_name);
				for (k = 0; k < randint(3); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_ANIMAL, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_ANIMAL);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_BLINK */
		case 160 + 4:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (see_m) monster_msg("%^s blinks away.", m_name);
				teleport_away(m_idx, 10);
				break;
			}

			/* RF6_TPORT */
		case 160 + 5:
			{
				if (dungeon_flags2 & DF2_NO_TELEPORT) break;  /* No teleport on special levels */
				else
				{
					if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
					if (see_m) monster_msg("%^s teleports away.", m_name);
					teleport_away(m_idx, MAX_SIGHT * 2 + 5);
					break;
				}
			}

			/* RF6_TELE_TO */
		case 160 + 6:
			{
				/* Not implemented */
				break;
			}

			/* RF6_TELE_AWAY */
		case 160 + 7:
			{
				if (dungeon_flags2 & DF2_NO_TELEPORT) break;

				if (!direct) break;
				else
				{
					bool resists_tele = FALSE;
					if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
					monster_msg("%^s teleports %s away.", m_name, t_name);


					if (tr_ptr->flags3 & (RF3_RES_TELE))
					{
						if (tr_ptr->flags1 & (RF1_UNIQUE))
						{
							if (see_t)
							{
								tr_ptr->r_flags3 |= RF3_RES_TELE;
								monster_msg("%^s is unaffected!", t_name);
							}
							resists_tele = TRUE;
						}
						else if (t_ptr->level > randint(100))
						{
							if (see_t)
							{
								tr_ptr->r_flags3 |= RF3_RES_TELE;
								monster_msg("%^s resists!", t_name);
							}
							resists_tele = TRUE;
						}
					}

					if (!resists_tele)
					{
						teleport_away(t_idx, MAX_SIGHT * 2 + 5);
					}
				}

				break;
			}

			/* RF6_TELE_LEVEL */
		case 160 + 8:
			{
				/* Not implemented */
				break;
			}

			/* RF6_DARKNESS */
		case 160 + 9:
			{
				if (!direct) break;
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s gestures in shadow.", m_name);
				if (seen)
					monster_msg("%^s is surrounded by darkness.", t_name);
				(void)project(m_idx, 3, y, x, 0, GF_DARK_WEAK, PROJECT_GRID | PROJECT_KILL);
				/* Lite up the room */
				unlite_room(y, x);
				break;
			}

			/* RF6_TRAPS */
		case 160 + 10:
			{
				/* Not implemented */
				break;
			}

			/* RF6_FORGET */
		case 160 + 11:
			{
				/* Not implemented */
				break;
			}

			/* RF6_ANIM_DEAD aka RF6_RAISE_DEAD */
		case 160 + 12:
			{
				disturb(1, 0);

				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (blind) monster_msg("%^s mumbles an eldritch chant.", m_name);
				else monster_msg("%^s screams 'EYGOORTS-TOGAAAAAAL, JEZEHH!'", m_name);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_RAISE, 1, 15);
				} else {
					monst_breath_monst(m_idx, y, x, GF_RAISE, 1, 10);
				}

				for (k = 0; k < randint(3); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_UNDEAD, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_UNDEAD);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");

				break;
			}

			/* RF6_S_BUG */
		case 160 + 13:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically codes some software bugs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BUG, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BUG);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_RNG */
		case 160 + 14:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically codes some RNGs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_RNG, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_RNG);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}


			/* RF6_S_THUNDERLORD */
		case 160 + 15:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons a Thunderlord!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_THUNDERLORD, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_THUNDERLORD);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF6_SUMMON_KIN */
		case 160 + 16:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons %s %s.",
					                 m_name, m_poss,
					                 ((r_ptr->flags1) & RF1_UNIQUE ?
					                  "minions" : "kin"));
				summon_kin_type = r_ptr->d_char;  /* Big hack */
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_KIN, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_KIN);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");


				break;
			}

			/* RF6_S_HI_DEMON */
		case 160 + 17:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons greater demons!", m_name);
				if (blind && count) monster_msg("You hear heavy steps nearby.");
				if (friendly)
					summon_specific_friendly(y, x, rlev, SUMMON_HI_DEMON, TRUE);
				else
					summon_cyber();
				break;
			}

			/* RF6_S_MONSTER */
		case 160 + 18:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons help!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_NO_UNIQUES, TRUE);
					else
						count += summon_specific(y, x, rlev, 0);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF6_S_MONSTERS */
		case 160 + 19:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons monsters!", m_name);
				for (k = 0; k < randint(5); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_NO_UNIQUES, TRUE);
					else
						count += summon_specific(y, x, rlev, 0);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_ANT */
		case 160 + 20:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons ants.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_ANT, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_ANT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_SPIDER */
		case 160 + 21:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons spiders.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_SPIDER, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_SPIDER);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_HOUND */
		case 160 + 22:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons hounds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HOUND, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HOUND);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_HYDRA */
		case 160 + 23:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons hydras.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HYDRA, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HYDRA);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_ANGEL */
		case 160 + 24:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons an angel!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_ANGEL, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_ANGEL);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF6_S_DEMON */
		case 160 + 25:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons a demon!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_DEMON, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_DEMON);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF6_S_UNDEAD */
		case 160 + 26:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons an undead adversary!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_UNDEAD, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_UNDEAD);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF6_S_DRAGON */
		case 160 + 27:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons a dragon!", m_name);
				for (k = 0; k < 1; k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_DRAGON, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_DRAGON);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			}

			/* RF6_S_HI_UNDEAD */
		case 160 + 28:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons greater undead!", m_name);
				for (k = 0; k < randint(6); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HI_UNDEAD_NO_UNIQUES, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HI_UNDEAD);
				}
				if (blind && count)
				{
					monster_msg("You hear many creepy things appear nearby.");
				}
				break;
			}

			/* RF6_S_HI_DRAGON */
		case 160 + 29:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons ancient dragons!", m_name);
				for (k = 0; k < randint(6); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HI_DRAGON_NO_UNIQUES, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HI_DRAGON);
				}
				if (blind && count)
				{
					monster_msg("You hear many powerful things appear nearby.");
				}
				break;
			}

			/* RF6_S_WRAITH */
		case 160 + 30:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons a wraith!", m_name);


				for (k = 0; k < randint(6); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_WRAITH);
				}

#if 0
				/* these are not Lords of Amber... */
				for (k = 0; k < 12; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HI_UNDEAD);
				}
#endif

				if (blind && count)
				{
					monster_msg("You hear immortal beings appear nearby.");
				}
				break;
			}

			/* RF6_S_UNIQUE */
		case 160 + 31:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons special opponents!", m_name);
				for (k = 0; k < randint(3); k++)
				{
					if (!friendly)
						count += summon_specific(y, x, rlev, SUMMON_UNIQUE);
				}
				for (k = 0; k < randint(3); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HI_UNDEAD_NO_UNIQUES, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HI_UNDEAD);
				}
				if (blind && count)
				{
					monster_msg("You hear many powerful things appear nearby.");
				}
				break;
			}

			/* RF11_BR_NERV */
		case 320 + 0:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes nerve at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_NERVE, breathdamage, 0);

				break;
			}
			/* RF11_BR_MIND */
		case 320 + 1:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes mind at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_MIND, breathdamage, 0);

				break;
			}
			/* RF11_BR_ETHE */
		case 320 + 2:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes ether at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_ETHER, breathdamage, 0);

				break;
			}
			/* RF11_BR_AMEB */
		case 320 + 3:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes amoebae at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_AMOEBAE, breathdamage, 0);

				break;
			}
			/* RF11_BR_RADI */
		case 320 + 4:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes radiowaves at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_RADIOWAVE, breathdamage, 0);

				break;
			}
			/* RF11_BR_VENO */
		case 320 + 5:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes superpoisonous gas at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_UNBREATH, breathdamage, 0);

				break;
			}
			/* RF11_BR_WATE */
		case 320 + 6:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes water at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_WATER, breathdamage, 0);

				break;
			}
			/* RF11_BR_ICEE */
		case 320 + 7:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear breathing noise.");
				else if (blind) monster_msg("%^s breathes.", m_name);
				else monster_msg("%^s breathes ice at %s.", m_name, t_name);
				sound(SOUND_BREATH);

				monst_breath_monst(m_idx, y, x, GF_ICE, breathdamage, 0);

				break;
			}

			/* RF11_BOULDER */
		case 320 + 8:
			{
				if (!see_either) monster_msg("You hear a strange noise.");
				else if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind) monster_msg("%^s makes a strange noise.", m_name);
				else monster_msg("%^s throws a boulder at %s.", m_name, t_name);
				sound(SOUND_SHOOT);
				if (p_ptr->nastytrap143) {
					monst_bolt_monst(m_idx, y, x, GF_ARROW, damroll(rlev + 1, 5) + randint(10) );
				} else {
					monst_bolt_monst(m_idx, y, x, GF_ARROW, damroll(rlev + 1, randint(4)) + randint(10) );
				}
				break;
			}

			/* RF11_PERFUME */
		case 320 + 9:
			{
				if (!see_either) monster_msg("You smell perfume.");
				else if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!blind) monster_msg("%^s spreads perfume at %s.", m_name, t_name);

				switch (randint(4)) {
					default:
					case 1:
						if (tr_ptr->flags3 & RF3_NO_FEAR)
						{
							if (see_t) monster_msg("%^s refuses to be frightened.", t_name);
						}
						else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
						{
							if (see_t) monster_msg("%^s refuses to be frightened.", t_name);
						}
						else
						{
							if (!(t_ptr->monfear) && see_t) monster_msg("%^s flees in terror!", t_name);
							t_ptr->monfear += rand_int(4) + 4;
						}
						break;
					case 2:
						if (tr_ptr->flags3 & RF3_NO_CONF)  /* Simulate blindness with confusion */
						{
							if (see_t) monster_msg("%^s is unaffected.", t_name);
						}
						else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
						{
							if (see_t) monster_msg("%^s is unaffected.", t_name);
						}
						else
						{
							if (see_t) monster_msg("%^s is blinded!", t_name);
							t_ptr->confused += 12 + (byte)rand_int(4);
						}
						break;
					case 3:
						if (tr_ptr->flags1 & RF1_UNIQUE)
						{
							if (see_t) monster_msg("%^s is unaffected.", t_name);
						}
						else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
						{
							if (see_t) monster_msg("%^s is unaffected.", t_name);
						}
						else
						{
							t_ptr->mspeed -= 10;
							if (see_t) monster_msg("%^s starts moving slower.", t_name);
						}
						break;
					case 4:
						if ((tr_ptr->flags1 & RF1_UNIQUE) ||
						                (tr_ptr->flags3 & RF3_NO_STUN))
						{
							if (see_t) monster_msg("%^s is unaffected.", t_name);
						}
						else if (t_ptr->level > randint((rlev - 10) < 1 ? 1 : (rlev - 10)) + 10)
						{
							if (see_t) monster_msg("%^s is unaffected.", t_name);
						}
						else
						{
							t_ptr->stunned += randint(4) + 4;
							if (see_t) monster_msg("%^s is paralyzed!", t_name);
						}
						break;
				}

				wake_up = TRUE;

				break;
			}

			/* RF12_BA_METE */
		case 352 + 0:
			{
				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (!see_either) monster_msg("You hear someone mumble frighteningly.");
				else if (blind) monster_msg("%^s mumbles frighteningly.", m_name);
				else monster_msg("%^s casts a meteor upon %s.", m_name, t_name);
				sound(SOUND_BREATH);
				if (p_ptr->nastytrap143) {
					monst_breath_monst(m_idx, y, x, GF_METEOR,
				                   (rlev * 5) + damroll(10, 10), 5);
				} else {
					monst_breath_monst(m_idx, y, x, GF_METEOR,
				                   (rlev * 5) + damroll(2, 10), 5);
				}

				break;
			}


			/* RF13_S_MOLD */
		case 384 + 0:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons molds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BIZARRE1, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BIZARRE1);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BAT */
		case 384 + 1:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons flapping things.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BIZARRE2, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BIZARRE2);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_QUYLTHULG */
		case 384 + 2:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons quylthulgs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BIZARRE3, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BIZARRE3);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_VORTEX */
		case 384 + 3:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons vortices.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BIZARRE4, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BIZARRE4);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_TREASURE */
		case 384 + 4:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically spawns some treasure.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BIZARRE6, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BIZARRE6);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_IMMOBILE */
		case 384 + 5:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons immobile creatures.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_MINE, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_MINE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_PEOPLE */
		case 384 + 6:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons people.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_PERSON, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_PERSON);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_ELEMENTAL */
		case 384 + 7:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons elementals.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_E, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_E);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_SNAKE */
		case 384 + 8:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s transforms sticks into snakes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_SNAKE, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_SNAKE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_ELDRITCH */
		case 384 + 9:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons horrors.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_ELDRITCH, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_ELDRITCH);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_CAT */
		case 384 + 10:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons cats.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_CAT, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_CAT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_RAT */
		case 384 + 11:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons rats.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_RAT, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_RAT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_WORM */
		case 384 + 12:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s opens up a can of whoop-ass.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_WORM, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_WORM);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_CLOTHES */
		case 384 + 13:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically spawns clothes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_CLOTHES, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_CLOTHES);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_HYBRID */
		case 384 + 14:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons hybrids.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HYBRID, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HYBRID);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BEETLE */
		case 384 + 15:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons beetles.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BEETLE, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BEETLE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_HORDE */
		case 384 + 16:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons hordes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HORDE, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HORDE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_GIANT */
		case 384 + 17:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons giants.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_GIANT, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_GIANT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_SEXY_GIRL */
		case 384 + 18:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons sexy girls.", m_name);
				for (k = 0; k < randint(2); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_SEXY_GIRL, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_SEXY_GIRL);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_TROLL */
		case 384 + 19:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons trolls.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_TROLL, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_TROLL);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_ORC */
		case 384 + 20:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons orcs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_ORC, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_ORC);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_MAN */
		case 384 + 21:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons men.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_MAN, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_MAN);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_WOMAN */
		case 384 + 22:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons women.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_WOMAN, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_WOMAN);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BREEDER */
		case 384 + 23:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons breeders.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BREEDER, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BREEDER);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_GOLEM */
		case 384 + 24:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons golems.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_GOLEM, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_GOLEM);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BIRD */
		case 384 + 25:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons birds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_BIRD, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_BIRD);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_INSECT */
		case 384 + 26:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons insects.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_INSECT, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_INSECT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_OGRE */
		case 384 + 27:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons ogres.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_OGRE, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_OGRE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_LIZARD */
		case 384 + 28:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons lizards.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_LIZARD, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_LIZARD);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_HULK */
		case 384 + 29:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons hulks.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_HULK, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_HULK);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_MONKEY */
		case 384 + 30:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons monkeys.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_MONKEY, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_MONKEY);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_EYE */
		case 384 + 31:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons eyes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_EYE, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_EYE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_JELLY */
		case 416 + 0:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons jellies.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_JELLY, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_JELLY);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_KOBOLD */
		case 416 + 1:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons kobolds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_KOBOLD, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_KOBOLD);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_QUADRUPED */
		case 416 + 2:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons quadrupeds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_QUADRUPED, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_QUADRUPED);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_YEEK */
		case 416 + 3:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons yeeks.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_YEEK, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_YEEK);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_SUMMONER */
		case 416 + 4:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically starts a summoning storm.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, SUMMON_SUMMONER, TRUE);
					else
						count += summon_specific(y, x, rlev, SUMMON_SUMMONER);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_RANDOM */
		case 416 + 5:
			{
				int summontype = pick_random_summon();

				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind || !see_m) monster_msg("%^s curses.", m_name);
					else monster_msg("%^s points all around, then curses.", m_name);
					break;
				}

				if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);
				if (blind || !see_m) monster_msg("%^s mumbles.", m_name);
				else monster_msg("%^s magically summons something random.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					if (friendly)
						count += summon_specific_friendly(y, x, rlev, summontype, TRUE);
					else
						count += summon_specific(y, x, rlev, summontype);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

		}

		if (wake_up)
		{
			t_ptr->csleep = 0;
		}


		/* Remember what the monster did, if we saw it */
		if (seen)
		{
			/* Inate spell */
			if (thrown_spell < 32*4)
			{
				r_ptr->r_flags4 |= (1L << (thrown_spell - 32 * 3));
				if (r_ptr->r_cast_inate < MAX_UCHAR) r_ptr->r_cast_inate++;
			}

			/* Bolt or Ball */
			else if (thrown_spell < 32*5)
			{
				r_ptr->r_flags5 |= (1L << (thrown_spell - 32 * 4));
				if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
			}

			/* Special spell */
			else if (thrown_spell < 32*6)
			{
				r_ptr->r_flags6 |= (1L << (thrown_spell - 32 * 5));
				if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
			}

			/* New spell */
			else if (thrown_spell < 32*11)
			{
				r_ptr->r_flags11 |= (1L << (thrown_spell - 32 * 10));
				if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
			}

			/* New spell */
			else if (thrown_spell < 32*12)
			{
				r_ptr->r_flags12 |= (1L << (thrown_spell - 32 * 11));
				if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
			}

			/* New spell */
			else if (thrown_spell < 32*13)
			{
				r_ptr->r_flags13 |= (1L << (thrown_spell - 32 * 12));
				if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
			}

			/* New spell */
			else if (thrown_spell < 32*14)
			{
				r_ptr->r_flags14 |= (1L << (thrown_spell - 32 * 13));
				if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
			}
		}

		/* Always take note of monsters that kill you ---
		* even accidentally */
		if (death && (r_ptr->r_deaths < MAX_SHORT))
		{
			r_ptr->r_deaths++;
		}

		/* A spell was cast */
		return (TRUE);
	}

	/* No enemy found */
	return (FALSE);
}


bool curse_equipment(int chance, int heavy_chance)
{
	bool changed = FALSE;

	bool willreturntrue = FALSE;

	u32b o1, o2, o3, o4, esp, o5, o6, o7, o8, o9, o10;
	object_type * o_ptr =
		&p_ptr->inventory[rand_range(INVEN_WIELD, INVEN_TOTAL - 1)];

	if (randint(100) > chance) return FALSE;

	if (!(o_ptr->k_idx)) return FALSE;

	object_flags(o_ptr, &o1, &o2, &o3, &o4, &o5, &o6, &o7, &o8, &o9, &o10, &esp);


	/* Extra, biased saving throw for blessed items */
	if ((o3 & (TR3_BLESSED)) && (randint(888) > chance))
	{
		char o_name[256];
		object_desc(o_name, o_ptr, FALSE, 0);
		msg_format("Your %s resist%s cursing!", o_name,
		           ((o_ptr->number > 1) ? "" : "s"));
		/* Hmmm -- can we wear multiple items? If not, this is unnecessary */
		return TRUE;
	}

	if (randint(100) <= heavy_chance)
	{
		if (!(o3 & TR3_HEAVY_CURSE))
			changed = TRUE;
		o_ptr->art_flags3 |= TR3_HEAVY_CURSE;
		o_ptr->art_flags3 |= TR3_CURSED;
		o_ptr->ident |= IDENT_CURSED;
	}
	else
	{
		if (!(o_ptr->ident & (IDENT_CURSED)))
			changed = TRUE;
		o_ptr->art_flags3 |= TR3_CURSED;
		o_ptr->ident |= IDENT_CURSED;
	}

	if (changed)
	{
		willreturntrue = TRUE;
		msg_print("There is a malignant black aura surrounding you...");
		if (o_ptr->note)
		{
			if (streq(quark_str(o_ptr->note), "uncursed"))
			{
				o_ptr->note = 0;
			}
		}
	}
	return willreturntrue;
}


void curse_equipment_dg(int chance, int heavy_chance)
{
	bool changed = FALSE;
	u32b o1, o2, o3, o4, esp, o5, o6, o7, o8, o9, o10;
	object_type * o_ptr =
		&p_ptr->inventory[rand_range(INVEN_WIELD, INVEN_TOTAL - 1)];

	if (randint(100) > chance) return;

	if (!(o_ptr->k_idx)) return;

	object_flags(o_ptr, &o1, &o2, &o3, &o4, &o5, &o6, &o7, &o8, &o9, &o10, &esp);


	/* Extra, biased saving throw for blessed items */
	if ((o3 & (TR3_BLESSED)) && (randint(888) > chance))
	{
		char o_name[256];
		object_desc(o_name, o_ptr, FALSE, 0);
		msg_format("Your %s resist%s cursing!", o_name,
		           ((o_ptr->number > 1) ? "" : "s"));
		/* Hmmm -- can we wear multiple items? If not, this is unnecessary */
		/* DG -- Yes we can, in the quiver */
		return;
	}

	if (randint(100) <= heavy_chance)
	{
		if (!(o3 & TR3_HEAVY_CURSE))
			changed = TRUE;
		o_ptr->art_flags3 |= TR3_HEAVY_CURSE;
		o_ptr->art_flags3 |= TR3_CURSED;
		if (!(o4 & TR4_DG_CURSE)) {
			o_ptr->art_flags4 |= TR4_DG_CURSE;
			o_ptr->morgycurse = TRUE;
		}
		o_ptr->ident |= IDENT_CURSED;
	}
	else
	{
		if (!(o_ptr->ident & (IDENT_CURSED)))
			changed = TRUE;
		o_ptr->art_flags3 |= TR3_CURSED;
		if (!(o4 & TR4_DG_CURSE)) {
			o_ptr->art_flags4 |= TR4_DG_CURSE;
			o_ptr->morgycurse = TRUE;
		}
		o_ptr->ident |= IDENT_CURSED;
	}

	if (changed)
	{
		msg_print("There is a malignant black aura surrounding you...");
		if (o_ptr->note)
		{
			if (streq(quark_str(o_ptr->note), "uncursed"))
			{
				o_ptr->note = 0;
			}
		}
	}
}

bool curse_equipment_prime(int chance, int heavy_chance)
{
	bool changed = FALSE;
	u32b o1, o2, o3, o4, esp, o5, o6, o7, o8, o9, o10;

	bool willreturntrue = FALSE;

	int whichslot = INVEN_OUTER;

	switch (randint(7)) {
		case 1:
		default:
			whichslot = INVEN_OUTER;
			break;
		case 2:
			whichslot = INVEN_ARM;
			break;
		case 3:
			whichslot = INVEN_HEAD;
			break;
		case 4:
			whichslot = INVEN_HANDS;
			break;
		case 5:
			whichslot = INVEN_FEET;
			break;
		case 6:
			whichslot = INVEN_WIELD;
			break;
		case 7:
			whichslot = INVEN_BODY;
			break;
	}

	object_type * o_ptr = &p_ptr->inventory[whichslot];

	if (randint(100) > chance) return FALSE;

	if (!(o_ptr->k_idx)) return FALSE;

	object_flags(o_ptr, &o1, &o2, &o3, &o4, &o5, &o6, &o7, &o8, &o9, &o10, &esp);


	/* Extra, biased saving throw for blessed items */
	if ((o3 & (TR3_BLESSED)) && (randint(222) > chance))
	{
		char o_name[256];
		object_desc(o_name, o_ptr, FALSE, 0);
		msg_format("Your %s resist%s cursing!", o_name,
		           ((o_ptr->number > 1) ? "" : "s"));
		/* Hmmm -- can we wear multiple items? If not, this is unnecessary */
		return TRUE;
	}

	if (randint(100) <= heavy_chance)
	{
		if (!(o3 & TR3_PERMA_CURSE))
			changed = TRUE;
		o_ptr->art_flags3 |= TR3_PERMA_CURSE;
		o_ptr->art_flags3 |= TR3_HEAVY_CURSE;
		o_ptr->art_flags3 |= TR3_CURSED;
		o_ptr->ident |= IDENT_CURSED;
	}
	else
	{
		if (!(o_ptr->ident & (IDENT_CURSED)))
			changed = TRUE;
		o_ptr->art_flags3 |= TR3_CURSED;
		o_ptr->ident |= IDENT_CURSED;
	}

	if (changed)
	{
		msg_print("There is a malignant black aura surrounding you...");
		willreturntrue = TRUE;
		if (o_ptr->note)
		{
			if (streq(quark_str(o_ptr->note), "uncursed"))
			{
				o_ptr->note = 0;
			}
		}
	}

	return willreturntrue;
}



/*
 * Creatures can cast spells, shoot missiles, and breathe.
 *
 * Returns "TRUE" if a spell (or whatever) was (successfully) cast.
 *
 * XXX XXX XXX This function could use some work, but remember to
 * keep it as optimized as possible, while retaining generic code.
 *
 * Verify the various "blind-ness" checks in the code.
 *
 * XXX XXX XXX Note that several effects should really not be "seen"
 * if the player is blind.  See also "effects.c" for other "mistakes".
 *
 * Perhaps monsters should breathe at locations *near* the player,
 * since this would allow them to inflict "partial" damage.
 *
 * Perhaps smart monsters should decline to use "bolt" spells if
 * there is a monster in the way, unless they wish to kill it.
 *
 * Note that, to allow the use of the "track_target" option at some
 * later time, certain non-optimal things are done in the code below,
 * including explicit checks against the "direct" variable, which is
 * currently always true by the time it is checked, but which should
 * really be set according to an explicit "projectable()" test, and
 * the use of generic "x,y" locations instead of the player location,
 * with those values being initialized with the player location.
 *
 * It will not be possible to "correctly" handle the case in which a
 * monster attempts to attack a location which is thought to contain
 * the player, but which in fact is nowhere near the player, since this
 * might induce all sorts of messages about the attack itself, and about
 * the effects of the attack, which the player might or might not be in
 * a position to observe.  Thus, for simplicity, it is probably best to
 * only allow "faulty" attacks by a monster if one of the important grids
 * (probably the initial or final grid) is in fact in view of the player.
 * It may be necessary to actually prevent spell attacks except when the
 * monster actually has line of sight to the player.  Note that a monster
 * could be left in a bizarre situation after the player ducked behind a
 * pillar and then teleported away, for example.
 *
 * Note that certain spell attacks do not use the "project()" function
 * but "simulate" it via the "direct" variable, which is always at least
 * as restrictive as the "project()" function.  This is necessary to
 * prevent "blindness" attacks and such from bending around walls, etc,
 * and to allow the use of the "track_target" option in the future.
 *
 * Note that this function attempts to optimize the use of spells for the
 * cases in which the monster has no spells, or has spells but cannot use
 * them, or has spells but they will have no "useful" effect.  Note that
 * this function has been an efficiency bottleneck in the past.
 *
 * Note the special "MFLAG_NICE" flag, which prevents a monster from using
 * any spell attacks until the player has had a single chance to move.
 */
bool make_attack_spell(int m_idx)
{
	int k, chance, thrown_spell, rlev, failrate;
	int spell[256], num = 0;
	u32b f2, f4, f5, f6, f11, f12, f13, f14;
	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);
	char m_name[80];
	bool no_inate = FALSE;
	int x, y;

	/* Amy edit: cleaning skill is there to reduce chance of breaths, but we don't want that to reach 0% */
	int druidsavingthrow = get_skill_scale(SKILL_CLEANING, 47);
	if (druidsavingthrow > 90) {
		int druidtempval = 90 + randint(druidsavingthrow - 90);
		druidsavingthrow = druidtempval;
	}

	bool druidsave = FALSE;

	/* Summon count */
	int count = 0;

	/* Extract the blind-ness */
	bool blind = (p_ptr->blind ? TRUE : FALSE);

	/* Extract the "see-able-ness" */
	bool seen = (!blind && m_ptr->ml);

	/* Assume "normal" target */
	bool normal = TRUE;

	/* Assume "projectable" */
	bool direct = TRUE;

	int breathmax = 1600;

	/* Target location */
	if (m_ptr->target > -1)
	{
		if (!m_ptr->target)
		{
			y = p_ptr->py;
			x = p_ptr->px;
		}
		else
		{
			return (FALSE);
		}
	}
	else return FALSE;

	/* Cannot cast spells when confused */
	if (m_ptr->confused) return (FALSE);

	/* Cannot cast spells when nice */
	if (m_ptr->mflag & (MFLAG_NICE)) return (FALSE);
	if (is_friend(m_ptr) >= 0) return (FALSE);

	/* Cannot attack the player if mortal and player fated to never die by the ... */
	/*if ((r_ptr->flags7 & RF7_MORTAL) && (p_ptr->no_mortal)) return (FALSE);*/

	/* Hack -- Extract the spell probability */
	chance = (r_ptr->freq_inate + r_ptr->freq_spell) / 2;

	/* Not allowed to cast spells */
	if (!chance) return (FALSE);

	if (stupid_monsters)
	{
		/* Only do spells occasionally */
		if (rand_int(100) >= chance) return (FALSE);
	}
	else
	{
		if (rand_int(100) >= chance) return (FALSE);

		/* Sometimes forbid inate attacks (breaths) */
		if (rand_int(100) >= (chance * 2)) no_inate = TRUE;
	}

	/* XXX XXX XXX Handle "track_target" option (?) */


	/* Hack -- require projectable player */
	if (normal)
	{
		/* Check range; elongation trap by Amy prevents this and allows them to fire from very far away */
		if ((m_ptr->cdis > MAX_RANGE_MONST) && !p_ptr->nastytrap210) return (FALSE);

		/* Check path */
		if (!projectable_monst(m_ptr->fy, m_ptr->fx, y, x)) return (FALSE);
	}

	/* Extract the monster level */
	rlev = ((m_ptr->level >= 1) ? m_ptr->level : 1);

	/* no breath can ever do more than monster level * 12 damage (Amy)
	 * that way, we don't have to specifically balance every single monster */
	if (!p_ptr->nastytrap143) {
		if (breathmax > (rlev * 12)) breathmax = (rlev * 12);
	}

	if (druidsavingthrow > randint(50 + rlev)) {
		if (magik(90)) druidsave = TRUE; /* make sure you can't reach 100% safety, not even against low-level monsters --Amy */
	}

	/* Extract the racial spell flags */
	f2 = r_ptr->flags2;
	f4 = r_ptr->flags4;
	f5 = r_ptr->flags5;
	f6 = r_ptr->flags6;
	f11 = r_ptr->flags11;
	f12 = r_ptr->flags12;
	f13 = r_ptr->flags13;
	f14 = r_ptr->flags14;

	if (!stupid_monsters)
	{
		/* Forbid inate attacks sometimes */
		if (no_inate) f4 = 0L;
	}

	/* Hack -- allow "desperate" spells */
	if ((r_ptr->flags2 & (RF2_SMART)) &&
	                (m_ptr->hp < m_ptr->maxhp / 10) &&
	                (rand_int(100) < 50))
	{
		/* Require intelligent spells */
		f4 &= (RF4_INT_MASK);
		f5 &= (RF5_INT_MASK);
		f6 &= (RF6_INT_MASK);
		f13 &= (RF13_INT_MASK);
		f14 &= (RF14_INT_MASK);

		/* No spells left */
		if (!f4 && !f5 && !f6 && !f11 && !f12 && !f13 && !f14) return (FALSE);
	}

	/* Remove the "ineffective" spells */
	remove_bad_spells(m_idx, &f4, &f5, &f6, &f11, &f13, &f14);

	/* No spells left */
	if (!f4 && !f5 && !f6 && !f11 && !f12 && !f13 && !f14 && !(f2 & (RF2_ELDRITCH_HORROR)) ) return (FALSE);

	if (!stupid_monsters)
	{
		/* Check for a clean bolt shot */
		if ((f4&(RF4_BOLT_MASK) || f5 & (RF5_BOLT_MASK) || f11 & (RF11_BOLT_MASK) ||
		                f6&(RF6_BOLT_MASK)) &&
		                !(r_ptr->flags2 & (RF2_STUPID)) &&
		                !clean_shot(m_ptr->fy, m_ptr->fx, y, x))
		{
			/* Remove spells that will only hurt friends */
			f4 &= ~(RF4_BOLT_MASK);
			f5 &= ~(RF5_BOLT_MASK);
			f6 &= ~(RF6_BOLT_MASK);
			f11 &= ~(RF11_BOLT_MASK);
		}

		/* Check for a possible summon */
		if ((f4 & (RF4_SUMMON_MASK) || f5 & (RF5_SUMMON_MASK) || f13 & (RF13_SUMMON_MASK) || f14 & (RF14_SUMMON_MASK) ||
		                f6 & (RF6_SUMMON_MASK)) &&
		                !(r_ptr->flags2 & (RF2_STUPID)) &&
		                !(summon_possible(y, x)))
		{
			/* Remove summoning spells */
			f4 &= ~(RF4_SUMMON_MASK);
			f5 &= ~(RF5_SUMMON_MASK);
			f6 &= ~(RF6_SUMMON_MASK);
			f13 &= ~(RF13_SUMMON_MASK);
			f14 &= ~(RF14_SUMMON_MASK);
		}

		/* No spells left */
		if (!f4 && !f5 && !f6 && !f11 && !f12 && !f13 && !f14 && !(f2 & (RF2_ELDRITCH_HORROR)) ) return (FALSE);
	}

	if (f2 & (RF2_ELDRITCH_HORROR)) spell[num++] = 45; /* eldritch blast, by Amy */

	/* Extract the "inate" spells (RF4) */
	for (k = 0; k < 32; k++)
	{
		if (f4 & (1L << k)) spell[num++] = k + 32 * 3;
	}

	/* Extract the "normal" spells (RF5) */
	for (k = 0; k < 32; k++)
	{
		if (f5 & (1L << k)) spell[num++] = k + 32 * 4;
	}

	/* Extract the "bizarre" spells (RF6) */
	for (k = 0; k < 32; k++)
	{
		if (f6 & (1L << k)) spell[num++] = k + 32 * 5;
	}

	/* Extract more spells (RF11) */
	for (k = 0; k < 32; k++)
	{
		if (f11 & (1L << k)) spell[num++] = k + 32 * 10;
	}

	/* Extract more spells (RF12) */
	for (k = 0; k < 32; k++)
	{
		if (f12 & (1L << k)) spell[num++] = k + 32 * 11;
	}

	/* Extract more spells (RF13) */
	for (k = 0; k < 32; k++)
	{
		if (f13 & (1L << k)) spell[num++] = k + 32 * 12;
	}

	/* Extract more spells (RF14) */
	for (k = 0; k < 32; k++)
	{
		if (f14 & (1L << k)) spell[num++] = k + 32 * 13;
	}

	/* No spells left */
	if (!num) return (FALSE);

	/* Stop if player is dead or gone */
	if (!alive || death) return (FALSE);

	/* Stop if player is leaving */
	if (p_ptr->leaving) return (FALSE);

	/* Get the monster name (or "it") */
	monster_desc(m_name, m_ptr, 0x00);

	if (stupid_monsters)
	{
		/* Choose a spell to cast */
		thrown_spell = spell[rand_int(num)];
	}
	else
	{
		thrown_spell = choose_attack_spell(m_idx, spell, num);

		/* Abort if no spell was chosen */
		if (!thrown_spell) return (FALSE);

		/* Calculate spell failure rate */
		failrate = 25 - (rlev + 3) / 4;

		/* Hack -- Stupid monsters will never fail (for jellies and such) */
		if (r_ptr->flags2 & (RF2_STUPID)) failrate = 0;

		/* spellcasting nastytrap by Amy makes it so that monsters never fail */
		if (p_ptr->nastytrap118) failrate = 0;

		/* Check for spell failure (inate attacks never fail)
		 * bleh, this is really stupid... stuff like BA_NUKE or BA_CHAO is smaller than 128, for example --Amy */
		if ((thrown_spell >= 128 && thrown_spell < 320) || (thrown_spell == 126) || (thrown_spell == 124) || (thrown_spell >= 352 && thrown_spell < 384) ) {
			if (rand_int(100) < failrate) {
				/* Message */
				msg_format("%^s tries to cast a spell, but fails.", m_name);

				return (TRUE);
			}
		}
	}

	/* Can the player disrupt its puny attempts? */
	if ((p_ptr->antimagic_dis >= m_ptr->cdis) && (magik(p_ptr->antimagic)) && (thrown_spell >= 128))
	{
		char m_poss[80];

		/* Get monster's possessive noun form ("the Illusionist's") */
		monster_desc(m_poss, m_ptr, 0x06);

		msg_format("Your anti-magic field disrupts %s spell.", m_poss);
	}
	else
	{
		char m_poss[80];
		char ddesc[80];

		/* Get the monster possessive ("his"/"her"/"its") */
		monster_desc(m_poss, m_ptr, 0x22);

		/* Hack -- Get the "died from" name */
		monster_desc(ddesc, m_ptr, 0x88);

		/* Cast the spell. */
		switch (thrown_spell)
		{
			/* RF2_ELDRITCH_HORROR */
			/* by Amy, because it makes no sense to be blasted only when the monster enters view and not while you continue to look at it... */
		case 45:
			{
				disturb(1, 0);
				sanity_blast(m_ptr, FALSE);
				break;
			}

			/* RF4_SHRIEK */
		case 96 + 0:
			{
				if (!direct) break;
				disturb(1, 0);
				msg_format("%^s makes a high pitched shriek.", m_name);
				aggravate_monsters(m_idx);
				break;
			}

			/* RF4_MULTIPLY */
		case 96 + 1:
			{
				break;
			}

			/* RF4_S_ANIMAL */
		case 96 + 2:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons an animal!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_ANIMAL);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF4_ROCKET */
		case 96 + 3:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);
				if (blind) msg_format("%^s shoots something.", m_name);
				else msg_format("%^s fires a rocket.", m_name);

				breath(m_idx, GF_ROCKET, breathdamage, 2);

				update_smart_learn(m_idx, DRS_SHARD);
				break;
			}

			/* RF4_ARROW_1 */
		case 96 + 4:
			{
				int boltdamage = damroll(1, 6) + (rlev / 20);

				disturb(1, 0);
				if (blind) msg_format("%^s makes a strange noise.", m_name);
				else msg_format("%^s fires an arrow.", m_name);
				if (player_blocking_chance(boltdamage)) {
					msg_print("Your shield blocks the projectile!");
				} else {
					bolt(m_idx, GF_ARROW, boltdamage);
					update_smart_learn(m_idx, DRS_REFLECT);
				}
				break;
			}

			/* RF4_ARROW_2 */
		case 96 + 5:
			{
				int boltdamage = damroll(3, 6) + (rlev / 15);
				if (rlev < 3) boltdamage = damroll(rlev, 6);

				disturb(1, 0);
				if (blind) msg_format("%^s makes a strange noise.", m_name);
				else msg_format("%^s fires an arrow!", m_name);
				if (player_blocking_chance(boltdamage)) {
					msg_print("Your shield blocks the projectile!");
				} else {
					bolt(m_idx, GF_ARROW, boltdamage);
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF4_ARROW_3 */
		case 96 + 6:
			{
				int boltdamage = damroll(5, 6) + (rlev / 10);
				if (rlev < 5) boltdamage = damroll(rlev, 6);

				disturb(1, 0);
				if (blind) msg_format("%^s makes a strange noise.", m_name);
				else msg_format("%^s fires a missile.", m_name);
				if (player_blocking_chance(boltdamage)) {
					msg_print("Your shield blocks the projectile!");
				} else {
					bolt(m_idx, GF_ARROW, boltdamage);
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF4_ARROW_4 */
		case 96 + 7:
			{
				int boltdamage = damroll(7, 6) + (rlev / 5);
				if (rlev < 5) boltdamage = damroll(rlev, 6);

				disturb(1, 0);
				if (blind) msg_format("%^s makes a strange noise.", m_name);
				else msg_format("%^s fires a missile!", m_name);
				if (player_blocking_chance(boltdamage)) {
					msg_print("Your shield blocks the projectile!");
				} else {
					bolt(m_idx, GF_ARROW, boltdamage);
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF4_BR_ACID */
		case 96 + 8:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes acid.", m_name);

				breath(m_idx, GF_ACID, breathdamage, 0);

				update_smart_learn(m_idx, DRS_ACID);
				break;
			}

			/* RF4_BR_ELEC */
		case 96 + 9:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes lightning.", m_name);

				breath(m_idx, GF_ELEC, breathdamage, 0);

				update_smart_learn(m_idx, DRS_ELEC);
				break;
			}

			/* RF4_BR_FIRE */
		case 96 + 10:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes fire.", m_name);

				breath(m_idx, GF_FIRE, breathdamage, 0);

				update_smart_learn(m_idx, DRS_FIRE);
				break;
			}

			/* RF4_BR_COLD */
		case 96 + 11:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes frost.", m_name);

				breath(m_idx, GF_COLD, breathdamage, 0);

				update_smart_learn(m_idx, DRS_COLD);
				break;
			}

			/* RF4_BR_POIS */
		case 96 + 12:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes gas.", m_name);

				breath(m_idx, GF_POIS, breathdamage, 0);

				update_smart_learn(m_idx, DRS_POIS);
				break;
			}


			/* RF4_BR_NETH */
		case 96 + 13:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 550) breathdamage = 550;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 550) breathdamage = 550;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes nether.", m_name);

				breath(m_idx, GF_NETHER, breathdamage, 0);

				update_smart_learn(m_idx, DRS_NETH);
				break;
			}

			/* RF4_BR_LITE */
		case 96 + 14:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes light.", m_name);

				breath(m_idx, GF_LITE, breathdamage, 0);

				update_smart_learn(m_idx, DRS_LITE);
				break;
			}

			/* RF4_BR_DARK */
		case 96 + 15:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes darkness.", m_name);

				breath(m_idx, GF_DARK, breathdamage, 0);

				update_smart_learn(m_idx, DRS_DARK);
				break;
			}

			/* RF4_BR_CONF */
		case 96 + 16:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes confusion.", m_name);

				breath(m_idx, GF_CONFUSION, breathdamage, 0);

				update_smart_learn(m_idx, DRS_CONF);
				break;
			}

			/* RF4_BR_SOUN */
		case 96 + 17:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes sound.", m_name);

				breath(m_idx, GF_SOUND, breathdamage, 0);

				update_smart_learn(m_idx, DRS_SOUND);
				break;
			}

			/* RF4_BR_CHAO */
		case 96 + 18:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 600) breathdamage = 600;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 600) breathdamage = 600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes chaos.", m_name);

				breath(m_idx, GF_CHAOS, breathdamage, 0);

				update_smart_learn(m_idx, DRS_CHAOS);
				break;
			}

			/* RF4_BR_DISE */
		case 96 + 19:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes disenchantment.", m_name);

				breath(m_idx, GF_DISENCHANT, breathdamage, 0);

				update_smart_learn(m_idx, DRS_DISEN);
				break;
			}

			/* RF4_BR_NEXU */
		case 96 + 20:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes nexus.", m_name);

				breath(m_idx, GF_NEXUS, breathdamage, 0);

				update_smart_learn(m_idx, DRS_NEXUS);
				break;
			}

			/* RF4_BR_TIME */
		case 96 + 21:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes time.", m_name);

				breath(m_idx, GF_TIME, breathdamage, 0);

				break;
			}

			/* RF4_BR_INER */
		case 96 + 22:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes inertia.", m_name);

				breath(m_idx, GF_INERTIA, breathdamage, 0);

				break;
			}

			/* RF4_BR_GRAV */
		case 96 + 23:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes gravity.", m_name);

				breath(m_idx, GF_GRAVITY, breathdamage, 0);

				break;
			}

			/* RF4_BR_SHAR */
		case 96 + 24:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes shards.", m_name);

				breath(m_idx, GF_SHARDS, breathdamage, 0);

				update_smart_learn(m_idx, DRS_SHARD);
				break;
			}

			/* RF4_BR_PLAS */
		case 96 + 25:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 150) breathdamage = 150;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes plasma.", m_name);

				breath(m_idx, GF_PLASMA, breathdamage, 0);

				break;
			}

			/* RF4_BR_WALL */
		case 96 + 26:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes force.", m_name);

				breath(m_idx, GF_FORCE, breathdamage, 0);

				break;
			}

			/* RF4_BR_MANA */
		case 96 + 27:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 250) breathdamage = 250;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes magical energy.", m_name);

				breath(m_idx, GF_MANA, breathdamage, 0);

				break;
			}

			/* RF4_BA_NUKE */
		case 96 + 28:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a ball of radiation.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_NUKE, (rlev + damroll(10, 6)), 2);
				} else {
					breath(m_idx, GF_NUKE, (rlev + damroll(2, 6)), 2);
				}
				update_smart_learn(m_idx, DRS_POIS);
				break;
			}

			/* RF4_BR_NUKE */
		case 96 + 29:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes toxic waste.", m_name);

				breath(m_idx, GF_NUKE, breathdamage, 0);

				update_smart_learn(m_idx, DRS_POIS);
				break;
			}

			/* RF4_BA_CHAO */
		case 96 + 30:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles frighteningly.", m_name);
				else msg_format("%^s invokes a raw chaos.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_CHAOS, (rlev * 2) + damroll(10, 10), 4);
				} else {
					breath(m_idx, GF_CHAOS, (rlev * 2) + damroll(2, 10), 4);
				}
				update_smart_learn(m_idx, DRS_CHAOS);
				break;
			}

			/* RF4_BR_DISI -> Disintegration breath! */
		case 96 + 31:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes disintegration.", m_name);

				breath(m_idx, GF_DISINTEGRATE, breathdamage, 0);

				break;
			}



			/* RF5_BA_ACID */
		case 128 + 0:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts an acid ball.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_ACID,
				       randint(rlev * 3) + 15, 2);
				} else {
					breath(m_idx, GF_ACID,
				       randint(rlev * 3) + 3, 2);
				}
				update_smart_learn(m_idx, DRS_ACID);
				break;
			}

			/* RF5_BA_ELEC */
		case 128 + 1:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a lightning ball.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_ELEC,
				       randint(rlev * 3 / 2) + 8, 2);
				} else {
					breath(m_idx, GF_ELEC,
				       randint(rlev * 3 / 2) + 2, 2);
				}
				update_smart_learn(m_idx, DRS_ELEC);
				break;
			}

			/* RF5_BA_FIRE */
		case 128 + 2:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a fire ball.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_FIRE,
				       randint(rlev * 7 / 2) + 10, 2);
				} else {
					breath(m_idx, GF_FIRE,
				       randint(rlev * 7 / 2) + 2, 2);
				}
				update_smart_learn(m_idx, DRS_FIRE);
				break;
			}

			/* RF5_BA_COLD */
		case 128 + 3:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a frost ball.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_COLD,
				       randint(rlev * 3 / 2) + 10, 2);
				} else {
					breath(m_idx, GF_COLD,
				       randint(rlev * 3 / 2) + 2, 2);
				}
				update_smart_learn(m_idx, DRS_COLD);
				break;
			}

			/* RF5_BA_POIS */
		case 128 + 4:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a stinking cloud.", m_name);
				breath(m_idx, GF_POIS,
				       damroll(12, 2), 2);
				update_smart_learn(m_idx, DRS_POIS);
				break;
			}

			/* RF5_BA_NETH */
		case 128 + 5:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a nether ball.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_NETHER,
				       (50 + damroll(10, 10) + rlev), 2);
				} else {
					breath(m_idx, GF_NETHER,
				       (10 + damroll(2, 10) + rlev), 2);
				}
				update_smart_learn(m_idx, DRS_NETH);
				break;
			}

			/* RF5_BA_WATE */
		case 128 + 6:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s gestures fluidly.", m_name);
				msg_print("You are engulfed in a whirlpool.");
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_WATER,
				       randint(rlev * 5 / 2) + 50, 4);
				} else {
					breath(m_idx, GF_WATER,
				       randint(rlev * 5 / 2) + 10, 4);
				}
				break;
			}

			/* RF5_BA_MANA */
		case 128 + 7:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles powerfully.", m_name);
				else msg_format("%^s invokes a mana storm.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_MANA,
				       (rlev * 5) + damroll(10, 10), 4);
				} else {
					breath(m_idx, GF_MANA,
				       (rlev * 5) + damroll(2, 10), 4);
				}
				break;
			}

			/* RF5_BA_DARK */
		case 128 + 8:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles powerfully.", m_name);
				else msg_format("%^s invokes a darkness storm.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_DARK,
				       (rlev * 5) + damroll(10, 10), 4);
				} else {
					breath(m_idx, GF_DARK,
				       (rlev * 5) + damroll(2, 10), 4);
				}
				update_smart_learn(m_idx, DRS_DARK);
				break;
			}

			/* RF5_DRAIN_MANA */
		case 128 + 9:
			{
				if (!direct) break;
				if (p_ptr->csp)
				{
					int r1;

					/* Disturb if legal */
					disturb(1, 0);

					/* Basic message */
					msg_format("%^s draws psychic energy from you!", m_name);

					/* Attack power */
					r1 = (randint(rlev) / 2) + 1;

					/* Full drain */
					if (r1 >= p_ptr->csp)
					{
						r1 = p_ptr->csp;
						p_ptr->csp = 0;
						p_ptr->csp_frac = 0;
					}

					/* Partial drain */
					else
					{
						p_ptr->csp -= r1;
					}

					/* Redraw mana */
					p_ptr->redraw |= (PR_MANA);

					/* Window stuff */
					p_ptr->window |= (PW_PLAYER);

					/* Heal the monster */
					if (m_ptr->hp < m_ptr->maxhp)
					{
						/* Heal */
						m_ptr->hp += (6 * r1);
						if (m_ptr->hp > m_ptr->maxhp) m_ptr->hp = m_ptr->maxhp;

						/* Redraw (later) if needed */
						if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);

						/* Special message */
						if (seen)
						{
							msg_format("%^s appears healthier.", m_name);
						}
					}
				}
				update_smart_learn(m_idx, DRS_MANA);
				break;
			}

			/* RF5_MIND_BLAST */
		case 128 + 10:
			{
				int sanitydamage;

				if (!direct) break;
				disturb(1, 0);
				if (!seen)
				{
					msg_print("You feel something focusing on your mind.");
				}
				else
				{
					msg_format("%^s gazes deep into your eyes.", m_name);
				}

				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					msg_print("Your mind is blasted by psionic energy.");

					if (!p_ptr->resist_conf || p_ptr->nastytrap28 || (rand_int(100) < 5) )
					{
						(void)set_confused(p_ptr->confused + rand_int(4) + 4);
					}

					if ( ( (!p_ptr->resist_chaos && !p_ptr->tempres_hallu) || p_ptr->nastytrap31 || (rand_int(100) < 5) ) && (randint(3) == 1))
					{
						(void) set_image(p_ptr->image + rand_int(250) + 150);
					}

					/* holy shit, up to 64 sanity damage regardless of the monster's level. that's crazy!
					 * let's have a scaling factor! --Amy */

					sanitydamage = damroll(8, 8);

					if (rlev < 32) {
						if (sanitydamage > (rlev * 2)) sanitydamage = rlev * 2;
					}

					take_sanity_hit(sanitydamage, ddesc);
				}
				break;
			}

			/* RF5_BRAIN_SMASH */
		case 128 + 11:
			{
				int sanitydamage;

				if (!direct) break;
				disturb(1, 0);
				if (!seen)
				{
					msg_print("You feel something focusing on your mind.");
				}
				else
				{
					msg_format("%^s looks deep into your eyes.", m_name);
				}

				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					msg_print("Your mind is blasted by psionic energy.");

					/* holy shit, up to 180 sanity damage regardless of the monster's level. that's crazy!
					 * let's have a scaling factor! --Amy */
					sanitydamage = damroll(12, 15);

					if (rlev < 60) {
						if (sanitydamage > (rlev * 3)) sanitydamage = rlev * 3;
					}

					take_sanity_hit(damroll(12, 15), ddesc);
					if (!p_ptr->resist_blind || p_ptr->nastytrap29 || (rand_int(100) < 5) )
					{
						(void)set_blind(p_ptr->blind + 8 + rand_int(8));
					}
					if (!p_ptr->resist_conf || p_ptr->nastytrap28 || (rand_int(100) < 5) )
					{
						(void)set_confused(p_ptr->confused + rand_int(4) + 4);
					}
					if (!p_ptr->free_act || (rand_int(p_ptr->nastytrap57 ? 20 : 100) == 0) )
					{
						if (!p_ptr->resist_nerve || magik(50)) {
							(void)set_paralyzed(p_ptr->paralyzed + rand_int(4) + 4);
						}
					}
					(void)set_slow(p_ptr->slow + rand_int(4) + 4);

					while ((rand_int(100) > player_actual_saving_throw()) && (randint(100) != 1) )
						(void)do_dec_stat(A_INT, STAT_DEC_NORMAL);
					while ((rand_int(100) > player_actual_saving_throw()) && (randint(100) != 1) )
						(void)do_dec_stat(A_WIS, STAT_DEC_NORMAL);

					if ( (!p_ptr->resist_chaos && !p_ptr->tempres_hallu) || p_ptr->nastytrap31 || (rand_int(100) < 5) )
					{
						(void) set_image(p_ptr->image + rand_int(250) + 150);
					}
				}
				break;
			}

			/* RF5_CAUSE_1 */
		case 128 + 12:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s points at you and curses.", m_name);
				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					curse_equipment(33, 0);
					if (rlev < 6) {
						int extrafactor = rlev / 2;
						if (extrafactor < 1) extrafactor = 1;
						take_hit(damroll(extrafactor, 8), ddesc);
					} else {
						take_hit(damroll(3, 8), ddesc);
					}
				}
				break;
			}

			/* RF5_CAUSE_2 */
		case 128 + 13:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s points at you and curses horribly.", m_name);
				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					curse_equipment(50, 5);
					if (rlev < 16) {
						int extrafactor = rlev / 2;
						if (extrafactor < 1) extrafactor = 1;
						take_hit(damroll(extrafactor, 8), ddesc);
					} else {
						take_hit(damroll(8, 8), ddesc);
					}
				}
				break;
			}

			/* RF5_CAUSE_3 */
		case 128 + 14:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles loudly.", m_name);
				else msg_format("%^s points at you, incanting terribly!", m_name);
				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					curse_equipment(80, 15);
					if (rlev < 36) {
						int extrafactor = rlev / 2;
						if (extrafactor < 1) extrafactor = 1;
						take_hit(damroll(extrafactor, 8), ddesc);
					} else {
						take_hit(damroll(10, 15), ddesc);
					}
				}
				break;
			}

			/* RF5_CAUSE_4 */
		case 128 + 15:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s screams the word 'DIE!'", m_name);
				else msg_format("%^s points at you, screaming the word DIE!", m_name);
				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					if (rlev < 56) {
						int extrafactor = rlev / 2;
						if (extrafactor < 1) extrafactor = 1;
						take_hit(damroll(extrafactor, 8), ddesc);
					} else {
						take_hit(damroll(15, 15), ddesc);
					}
					(void)set_cut(p_ptr->cut + damroll(10, 10));
				}
				break;
			}

			/* RF5_BO_ACID */
		case 128 + 16:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a acid bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_ACID, damroll(7, 8) + (rlev / 3));
				} else {
					bolt(m_idx, GF_ACID, damroll(2, 8) + (rlev / 3));
				}
				update_smart_learn(m_idx, DRS_ACID);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_ELEC */
		case 128 + 17:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a lightning bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_ELEC, damroll(4, 8) + (rlev / 3));
				} else {
					bolt(m_idx, GF_ELEC, damroll(1, 8) + (rlev / 3));
				}
				update_smart_learn(m_idx, DRS_ELEC);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_FIRE */
		case 128 + 18:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a fire bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_FIRE, damroll(9, 8) + (rlev / 3));
				} else {
					bolt(m_idx, GF_FIRE, damroll(2, 8) + (rlev / 3));
				}
				update_smart_learn(m_idx, DRS_FIRE);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_COLD */
		case 128 + 19:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a frost bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_COLD, damroll(6, 8) + (rlev / 3));
				} else {
					bolt(m_idx, GF_COLD, damroll(2, 8) + (rlev / 3));
				}
				update_smart_learn(m_idx, DRS_COLD);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_POIS */
		case 128 + 20:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a poison bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_POIS, damroll(5, 8) + (rlev / 3));
				} else {
					bolt(m_idx, GF_POIS, damroll(1, 8) + (rlev / 3));
				}
				update_smart_learn(m_idx, DRS_POIS);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_NETH */
		case 128 + 21:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a nether bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_NETHER, 30 + damroll(5, 5) + (rlev * 3) / 2);
				} else {
					bolt(m_idx, GF_NETHER, 6 + damroll(1, 5) + (rlev * 3) / 2);
				}
				update_smart_learn(m_idx, DRS_NETH);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_WATE */
		case 128 + 22:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a water bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_WATER, damroll(10, 10) + (rlev));
				} else {
					bolt(m_idx, GF_WATER, damroll(2, 10) + (rlev));
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_MANA */
		case 128 + 23:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a mana bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_MANA, randint(rlev * 7 / 2) + 50);
				} else {
					bolt(m_idx, GF_MANA, randint(rlev * 7 / 2) + 10);
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_PLAS */
		case 128 + 24:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a plasma bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_PLASMA, 10 + damroll(8, 7) + (rlev));
				} else {
					bolt(m_idx, GF_PLASMA, 2 + damroll(2, 7) + (rlev));
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_BO_ICEE */
		case 128 + 25:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts an ice bolt.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_ICE, damroll(6, 6) + (rlev));
				} else {
					bolt(m_idx, GF_ICE, damroll(2, 6) + (rlev));
				}
				update_smart_learn(m_idx, DRS_COLD);
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_MISSILE */
		case 128 + 26:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a magic missile.", m_name);
				if (p_ptr->nastytrap143) {
					bolt(m_idx, GF_MISSILE, damroll(2, 6) + (rlev / 3));
				} else {
					bolt(m_idx, GF_MISSILE, damroll(1, 6) + (rlev / 3));
				}
				update_smart_learn(m_idx, DRS_REFLECT);
				break;
			}

			/* RF5_SCARE */
		case 128 + 27:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles, and you hear scary noises.", m_name);
				else msg_format("%^s casts a fearful illusion.", m_name);
				if (p_ptr->resist_fear && !p_ptr->nastytrap30 && (rand_int(100) > 4) )
				{
					msg_print("You refuse to be frightened.");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You refuse to be frightened.");
				}
				else
				{
					(void)set_afraid(p_ptr->afraid + rand_int(4) + 4);
				}
				update_smart_learn(m_idx, DRS_FEAR);
				break;
			}

			/* RF5_BLIND */
		case 128 + 28:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s casts a spell, burning your eyes!", m_name);
				if (p_ptr->resist_blind && !p_ptr->nastytrap29 && (rand_int(100) > 4) )
				{
					msg_print("You are unaffected!");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					(void)set_blind(12 + rand_int(4));
				}
				update_smart_learn(m_idx, DRS_BLIND);
				break;
			}

			/* RF5_CONF */
		case 128 + 29:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles, and you hear puzzling noises.", m_name);
				else msg_format("%^s creates a mesmerizing illusion.", m_name);
				if (p_ptr->resist_conf && !p_ptr->nastytrap28 && (rand_int(100) > 4) )
				{
					msg_print("You disbelieve the feeble spell.");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You disbelieve the feeble spell.");
				}
				else
				{
					(void)set_confused(p_ptr->confused + rand_int(4) + 4);
				}
				update_smart_learn(m_idx, DRS_CONF);
				break;
			}

			/* RF5_SLOW */
		case 128 + 30:
			{
				if (!direct) break;
				disturb(1, 0);
				msg_format("%^s drains power from your muscles!", m_name);
				if (p_ptr->free_act && (rand_int(p_ptr->nastytrap57 ? 20 : 100) > 0) )
				{
					msg_print("You are unaffected!");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					(void)set_slow(p_ptr->slow + rand_int(4) + 4);
				}
				update_smart_learn(m_idx, DRS_FREE);
				break;
			}

			/* RF5_HOLD */
		case 128 + 31:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s stares deep into your eyes!", m_name);
				if (p_ptr->free_act && (rand_int(p_ptr->nastytrap57 ? 20 : 100) > 0) )
				{
					msg_print("You are unaffected!");
				}
				else if (p_ptr->resist_nerve && magik(50))
				{
					msg_print("You are unaffected!");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_format("You resist the effects!");
				}
				else
				{
					(void)set_paralyzed(p_ptr->paralyzed + rand_int(4) + 4);
				}
				update_smart_learn(m_idx, DRS_FREE);
				break;
			}



			/* RF6_HASTE */
		case 160 + 0:
			{
				disturb(1, 0);
				if (blind)
				{
					msg_format("%^s mumbles.", m_name);
				}
				else
				{
					msg_format("%^s concentrates on %s body.", m_name, m_poss);
				}

				/* Allow quick speed increases to base+10 */
				if (m_ptr->mspeed < m_ptr->speed + 10)
				{
					msg_format("%^s starts moving faster.", m_name);
					m_ptr->mspeed += 10;
				}

				/* Allow small speed increases to base+20 */
				else if (m_ptr->mspeed < m_ptr->speed + 20)
				{
					msg_format("%^s starts moving faster.", m_name);
					m_ptr->mspeed += 2;
				}

				break;
			}

			/* RF6_HAND_DOOM */
		case 160 + 1:
			{
				disturb(1, 0);
				msg_format("%^s invokes the Hand of Doom!", m_name);
				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_format("You resist the effects!");
				}
				else
				{
					int dummy = (((s32b) ((65 + randint(25)) * (p_ptr->chp))) / 100);
					int maxdummy = damroll(15, 30);
					if (dummy > maxdummy) dummy = maxdummy;
					msg_print("Your feel your life fade away!");
					take_hit(dummy, m_name);
					curse_equipment(100, 20);

					if (p_ptr->chp < 1) p_ptr->chp = 1;
				}
				break;
			}

			/* RF6_HEAL */
		case 160 + 2:
			{
				disturb(1, 0);

				/* Message */
				if (blind)
				{
					msg_format("%^s mumbles.", m_name);
				}
				else
				{
					msg_format("%^s concentrates on %s wounds.", m_name, m_poss);
				}

				/* Heal some */
				m_ptr->hp += (rlev * 6);

				/* Fully healed */
				if (m_ptr->hp >= m_ptr->maxhp)
				{
					/* Fully healed */
					m_ptr->hp = m_ptr->maxhp;

					/* Message */
					if (seen)
					{
						msg_format("%^s looks completely healed!", m_name);
					}
					else
					{
						msg_format("%^s sounds completely healed!", m_name);
					}
				}

				/* Partially healed */
				else
				{
					/* Message */
					if (seen)
					{
						msg_format("%^s looks healthier.", m_name);
					}
					else
					{
						msg_format("%^s sounds healthier.", m_name);
					}
				}

				/* Redraw (later) if needed */
				if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);

				/* Cancel fear */
				if (m_ptr->monfear)
				{
					/* Cancel fear */
					m_ptr->monfear = 0;

					/* Message */
					msg_format("%^s recovers %s courage.", m_name, m_poss);
				}
				break;
			}

			/* RF6_S_ANIMALS */
		case 160 + 3:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons some animals!", m_name);
				for (k = 0; k < randint(3); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_ANIMAL);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_BLINK */
		case 160 + 4:
			{
				disturb(1, 0);
				msg_format("%^s blinks away.", m_name);
				teleport_away(m_idx, 10);
				break;
			}

			/* RF6_TPORT */
		case 160 + 5:
			{
				disturb(1, 0);
				msg_format("%^s teleports away.", m_name);
				teleport_away(m_idx, MAX_SIGHT * 2 + 5);
				break;
			}

			/* RF6_TELE_TO */
		case 160 + 6:
			{
				if (!direct) break;
				disturb(1, 0);
				msg_format("%^s commands you to return.", m_name);
				teleport_player_to(m_ptr->fy, m_ptr->fx);
				break;
			}

			/* RF6_TELE_AWAY */
		case 160 + 7:
			{
				if (!direct) break;
				disturb(1, 0);
				msg_format("%^s teleports you away.", m_name);
				teleport_player(100);
				break;
			}

			/* RF6_TELE_LEVEL */
		case 160 + 8:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles strangely.", m_name);
				else msg_format("%^s gestures at your feet.", m_name);
				if (p_ptr->resist_nexus && magik(90) && !p_ptr->nastytrap96) /* not 100% protection anymore --Amy */
				{
					msg_print("You are unaffected!");
				}
				else if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else
				{
					teleport_player_level();
				}
				update_smart_learn(m_idx, DRS_NEXUS);
				break;
			}

			/* RF6_DARKNESS */
		case 160 + 9:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s gestures in shadow.", m_name);
				(void)unlite_area(0, 3);
				break;
			}

			/* RF6_TRAPS */
		case 160 + 10:
			{
				if (!direct) break;
				disturb(1, 0);
				if (blind) cmsg_format(TERM_ORANGE, "%^s mumbles, and then cackles evilly.", m_name);
				else cmsg_format(TERM_ORANGE, "%^s casts a spell and cackles evilly.", m_name);
				msg_print(NULL);
				(void)trap_creation();
				alloc_trap(); /* by Amy: make one random trap somewhere, instead of only overwriting existing traps */
				break;
			}

			/* RF6_FORGET */
		case 160 + 11:
			{
				if (!direct) break;
				disturb(1, 0);
				msg_format("%^s tries to blank your mind.", m_name);

				if (rand_int(100) < player_actual_saving_throw())
				{
					msg_print("You resist the effects!");
				}
				else if (lose_all_info())
				{
					msg_print("Your memories fade away.");
				}
				break;
			}

			/* RF6_ANIM_DEAD aka RF6_RAISE_DEAD */
		case 160 + 12:
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles an eldritch chant.", m_name);
				else msg_format("%^s screams 'EYGOORTS-TOGAAAAAAL, JEZEHH!'", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_RAISE,
				       (rlev * 2) + damroll(4, 4), 15);
				} else {
					breath(m_idx, GF_RAISE,
				       (rlev) + damroll(2, 10), 10);
				}

				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_UNDEAD);
				}
				if (blind && count) monster_msg("You hear something appear nearby.");
				break;
			break;

			/* RF6_S_BUG */
		case 160 + 13:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically codes some software bugs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BUG);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_RNG */
		case 160 + 14:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically codes some RNGs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_RNG);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_THUNDERLORD */
		case 160 + 15:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons a Thunderlord!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_THUNDERLORD);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_SUMMON_KIN */
		case 160 + 16:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons %s %s.",
					                m_name, m_poss,
					                ((r_ptr->flags1) & RF1_UNIQUE ?
					                 "minions" : "kin"));
				summon_kin_type = r_ptr->d_char;  /* Big hack */

				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_KIN);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");

				break;
			}

			/* RF6_S_HI_DEMON */
		case 160 + 17:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons greater demons!", m_name);
				if (blind && count) msg_print("You hear heavy steps nearby.");
				summon_cyber();
				break;
			}

			/* RF6_S_MONSTER */
		case 160 + 18:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons help!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, 0);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_S_MONSTERS */
		case 160 + 19:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons monsters!", m_name);
				for (k = 0; k < randint(5); k++)
				{
					count += summon_specific(y, x, rlev, 0);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_ANT */
		case 160 + 20:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons ants.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_ANT);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_SPIDER */
		case 160 + 21:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons spiders.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_SPIDER);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_HOUND */
		case 160 + 22:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons hounds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HOUND);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_HYDRA */
		case 160 + 23:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons hydras.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HYDRA);
				}
				if (blind && count) msg_print("You hear many things appear nearby.");
				break;
			}

			/* RF6_S_ANGEL */
		case 160 + 24:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons an angel!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_ANGEL);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_S_DEMON */
		case 160 + 25:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons a demon!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_DEMON);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_S_UNDEAD */
		case 160 + 26:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons an undead adversary!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_UNDEAD);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_S_DRAGON */
		case 160 + 27:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons a dragon!", m_name);
				for (k = 0; k < 1; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_DRAGON);
				}
				if (blind && count) msg_print("You hear something appear nearby.");
				break;
			}

			/* RF6_S_HI_UNDEAD */
		case 160 + 28:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons greater undead!", m_name);
				for (k = 0; k < randint(6); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HI_UNDEAD);
				}
				if (blind && count)
				{
					msg_print("You hear many creepy things appear nearby.");
				}
				break;
			}

			/* RF6_S_HI_DRAGON */
		case 160 + 29:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons ancient dragons!", m_name);
				for (k = 0; k < randint(6); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HI_DRAGON);
				}
				if (blind && count)
				{
					msg_print("You hear many powerful things appear nearby.");
				}
				break;
			}

			/* RF6_S_WRAITH */
		case 160 + 30:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons Wraith!", m_name);


				for (k = 0; k < randint(6); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_WRAITH);
				}

#if 0
				/* these are not Lords of Amber... */
				for (k = 0; k < 12; k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HI_UNDEAD);
				}
#endif

				if (blind && count)
				{
					msg_print("You hear immortal beings appear nearby.");
				}
				break;
			}

			/* RF6_S_UNIQUE */
		case 160 + 31:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons special opponents!", m_name);
				for (k = 0; k < randint(3); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_UNIQUE);
				}
				for (k = 0; k < randint(3); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HI_UNDEAD);
				}
				if (blind && count)
				{
					msg_print("You hear many powerful things appear nearby.");
				}
				break;
			}

			/* RF11_BR_NERV */
		case 320 + 0:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes nerve.", m_name);

				breath(m_idx, GF_NERVE, breathdamage, 0);

				break;
			}
			/* RF11_BR_MIND */
		case 320 + 1:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 500) breathdamage = 500;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes mind.", m_name);

				breath(m_idx, GF_MIND, breathdamage, 0);

				break;
			}
			/* RF11_BR_ETHE */
		case 320 + 2:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes ether.", m_name);

				breath(m_idx, GF_ETHER, breathdamage, 0);

				break;
			}
			/* RF11_BR_AMEB */
		case 320 + 3:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 400) breathdamage = 400;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes amoebae.", m_name);

				breath(m_idx, GF_AMOEBAE, breathdamage, 0);

				break;
			}
			/* RF11_BR_RADI */
		case 320 + 4:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 200) breathdamage = 200;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes radiowaves.", m_name);

				breath(m_idx, GF_RADIOWAVE, breathdamage, 0);

				break;
			}
			/* RF11_BR_VENO */
		case 320 + 5:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 800) breathdamage = 800;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes superpoisonous gas.", m_name);

				breath(m_idx, GF_UNBREATH, breathdamage, 0);

				update_smart_learn(m_idx, DRS_POIS);
				break;
			}
			/* RF11_BR_WATE */
		case 320 + 6:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 6;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				} else {
					breathdamage = m_ptr->hp / 8;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 300) breathdamage = 300;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes water.", m_name);

				breath(m_idx, GF_WATER, breathdamage, 0);

				break;
			}
			/* RF11_BR_ICEE */
		case 320 + 7:
			{
				int breathdamage;
				if (p_ptr->nastytrap143) {
					breathdamage = m_ptr->hp / 3;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				} else {
					breathdamage = m_ptr->hp / 4;
					if (!p_ptr->nastytrap150) {
						if (breathdamage > 1600) breathdamage = 1600;
					}
				}
				if (breathdamage > breathmax) breathdamage = breathmax;

				disturb(1, 0);

				if (druidsave) {
					msg_format("%^s coughs.", m_name);
					break;
				}

				if (blind) msg_format("%^s breathes.", m_name);
				else msg_format("%^s breathes ice.", m_name);

				breath(m_idx, GF_ICE, breathdamage, 0);

				update_smart_learn(m_idx, DRS_COLD);
				break;
			}

			/* RF11_BOULDER */
		case 320 + 8:
			{
				int boltdamage = damroll((rlev / 2) + 1, randint(4));
				if (p_ptr->nastytrap143) boltdamage = damroll(rlev + 1, 5);

				disturb(1, 0);
				if (blind) msg_format("%^s makes a strange noise.", m_name);
				else msg_format("%^s throws a boulder!", m_name);
				/* boulders can't be reflected, but you can dodge or block them --Amy */
				if (player_blocking_chance(boltdamage)) {
					msg_print("Your shield blocks the projectile!");
				} else {
					bolt_cantreflect(m_idx, GF_ARROW, boltdamage);
				}
				break;
			}

			/* RF11_PERFUME */
		case 320 + 9:
			{
				disturb(1, 0);

				switch (randint(10)) {
					default:
					case 1:
						if (blind) msg_print("Urgh! You inhale some vile stench!");
						else msg_format("Urgh! You inhale the vile stench that emanates from %s!", m_name);
						break;
					case 2:
						if (blind) msg_print("The perfume is beguiling, and you have trouble concentrating!");
						else msg_format("%^s's perfume is beguiling, and you have trouble concentrating!", m_name);
						break;
					case 3:
						if (blind) msg_print("The feminine scent makes you dizzy.");
						else msg_format("You deeply inhale %s's feminine scent.", m_name);
						break;
					case 4:
						if (blind) msg_print("An odor cloud made of concentrated perfume infiltrates your nose!");
						else msg_format("%^s's odor cloud made of concentrated perfume infiltrates your nose!", m_name);
						break;
					case 5:
						if (blind) msg_print("Your lungs are having trouble dealing with the asphyxiating stench that wafts through the dungeon!");
						else msg_format("Your lungs are having trouble dealing with the asphyxiating stench that comes from %s!", m_name);
						break;
					case 6:
						if (blind) msg_print("You are hit by a fragrance cloud!");
						else msg_format("%^s attacks you with a fragrance cloud!", m_name);
						break;
					case 7:
						if (blind) msg_print("You get dizzy from inhaling the intense aroma of perfume!");
						else msg_format("You get dizzy from inhaling the intense aroma of %s's perfume!", m_name);
						break;
					case 8:
						msg_print("The lovely scent of perfume floods your nostrils... but it's getting ever stronger, and you can hardly breathe!");
						break;
					case 9:
						if (blind) msg_print("You sense a perfume that is so scentful, it reminds you of what your aunt smells like when she comes for a visit on Christmas! Ugh!");
						else msg_format("%^s's perfume is so scentful that it reminds you of what your aunt smells like when she comes for a visit on Christmas! Ugh!", m_name);
						break;
					case 10:
						if (blind) msg_print("You sense an odor that reminds you of an oriental brothel! What an intrusive perfume is that, anyway?");
						else msg_format("%^s's odor reminds you of an oriental brothel! What an intrusive perfume is that, anyway?", m_name);
						break;
				}

				do_fart_effect();

				break;
			}


			/* RF12_BA_METE */
		case 352 + 0:
			{
				disturb(1, 0);
				if (blind) msg_format("%^s mumbles powerfully.", m_name);
				else msg_format("%^s launches a meteor.", m_name);
				if (p_ptr->nastytrap143) {
					breath(m_idx, GF_METEOR,
				       (rlev * 5) + damroll(10, 10), 5);
				} else {
					breath(m_idx, GF_METEOR,
				       (rlev * 5) + damroll(2, 10), 5);
				}
				break;
			}

			/* RF13_S_MOLD */
		case 384 + 0:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons molds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BIZARRE1);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BAT */
		case 384 + 1:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons flapping things.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BIZARRE2);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_QUYLTHULG */
		case 384 + 2:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons quylthulgs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BIZARRE3);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_VORTEX */
		case 384 + 3:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons vortices.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BIZARRE4);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_TREASURE */
		case 384 + 4:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically spawns some treasure.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BIZARRE6);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_IMMOBILE */
		case 384 + 5:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons immobile creatures.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_MINE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_PEOPLE */
		case 384 + 6:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons people.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_PERSON);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_ELEMENTAL */
		case 384 + 7:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons elementals.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_E);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_SNAKE */
		case 384 + 8:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s transforms sticks into snakes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_SNAKE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_ELDRITCH */
		case 384 + 9:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons horrors.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_ELDRITCH);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_CAT */
		case 384 + 10:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons cats.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_CAT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_RAT */
		case 384 + 11:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons rats.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_RAT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_WORM */
		case 384 + 12:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s opens up a can of whoop-ass.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_WORM);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_CLOTHES */
		case 384 + 13:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically spawns clothes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_CLOTHES);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_HYBRID */
		case 384 + 14:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons hybrids.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HYBRID);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BEETLE */
		case 384 + 15:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons beetles.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BEETLE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_HORDE */
		case 384 + 16:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons hordes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HORDE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_GIANT */
		case 384 + 17:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons giants.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_GIANT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_SEXY_GIRL */
		case 384 + 18:
			{
				if (!p_ptr->nastytrap174 && magik(80)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons sexy girls.", m_name);
				for (k = 0; k < randint(2); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_SEXY_GIRL);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_TROLL */
		case 384 + 19:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons trolls.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_TROLL);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_ORC */
		case 384 + 20:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons orcs.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_ORC);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_MAN */
		case 384 + 21:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons men.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_MAN);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_WOMAN */
		case 384 + 22:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons women.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_WOMAN);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BREEDER */
		case 384 + 23:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons breeders.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BREEDER);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_GOLEM */
		case 384 + 24:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons golems.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_GOLEM);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_BIRD */
		case 384 + 25:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons birds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_BIRD);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_INSECT */
		case 384 + 26:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons insects.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_INSECT);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_OGRE */
		case 384 + 27:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons ogres.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_OGRE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_LIZARD */
		case 384 + 28:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons lizards.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_LIZARD);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_HULK */
		case 384 + 29:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons hulks.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_HULK);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_MONKEY */
		case 384 + 30:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons monkeys.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_MONKEY);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF13_S_EYE */
		case 384 + 31:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons eyes.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_EYE);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_JELLY */
		case 416 + 0:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons jellies.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_JELLY);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_KOBOLD */
		case 416 + 1:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons kobolds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_KOBOLD);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_QUADRUPED */
		case 416 + 2:
			{
				if (!p_ptr->nastytrap174 && magik(66)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons quadrupeds.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_QUADRUPED);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_YEEK */
		case 416 + 3:
			{
				if (!p_ptr->nastytrap174 && magik(50)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons yeeks.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_YEEK);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_SUMMONER */
		case 416 + 4:
			{
				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically starts a summoning storm.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, SUMMON_SUMMONER);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

			/* RF14_S_RANDOM */
		case 416 + 5:
			{
				int summontype = pick_random_summon();

				if (!p_ptr->nastytrap174 && magik(75)) {
					if (blind) msg_format("%^s curses.", m_name);
					else msg_format("%^s points at you, then curses.", m_name);
					break;
				}

				disturb(1, 0);
				if (blind) msg_format("%^s mumbles.", m_name);
				else msg_format("%^s magically summons something random.", m_name);
				for (k = 0; k < randint(4); k++)
				{
					count += summon_specific(y, x, rlev, summontype);
				}
				if (blind && count) monster_msg("You hear many things appear nearby.");
				break;
			}

		}
	}

	/* Remember what the monster did to us */
	if (seen)
	{
		if (thrown_spell == 45)
		{
			r_ptr->r_flags2 |= RF2_ELDRITCH_HORROR;
		}

		/* Inate spell */
		else if (thrown_spell < 32*4)
		{
			r_ptr->r_flags4 |= (1L << (thrown_spell - 32 * 3));
			if (r_ptr->r_cast_inate < MAX_UCHAR) r_ptr->r_cast_inate++;
		}

		/* Bolt or Ball */
		else if (thrown_spell < 32*5)
		{
			r_ptr->r_flags5 |= (1L << (thrown_spell - 32 * 4));
			if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
		}

		/* Special spell */
		else if (thrown_spell < 32*6)
		{
			r_ptr->r_flags6 |= (1L << (thrown_spell - 32 * 5));
			if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
		}

		/* New spell */
		else if (thrown_spell < 32*11)
		{
			r_ptr->r_flags11 |= (1L << (thrown_spell - 32 * 10));
			if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
		}

		/* New spell */
		else if (thrown_spell < 32*12)
		{
			r_ptr->r_flags12 |= (1L << (thrown_spell - 32 * 11));
			if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
		}

		/* New spell */
		else if (thrown_spell < 32*13)
		{
			r_ptr->r_flags13 |= (1L << (thrown_spell - 32 * 12));
			if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
		}

		/* New spell */
		else if (thrown_spell < 32*14)
		{
			r_ptr->r_flags14 |= (1L << (thrown_spell - 32 * 13));
			if (r_ptr->r_cast_spell < MAX_UCHAR) r_ptr->r_cast_spell++;
		}
	}


	/* Always take note of monsters that kill you */
	if (death && (r_ptr->r_deaths < MAX_SHORT))
	{
		r_ptr->r_deaths++;
	}

	/* A spell was cast */
	return (TRUE);
}


/*
 * Returns whether a given monster will try to run from the player.
 *
 * Monsters will attempt to avoid very powerful players.  See below.
 *
 * Because this function is called so often, little details are important
 * for efficiency.  Like not using "mod" or "div" when possible.  And
 * attempting to check the conditions in an optimal order.  Note that
 * "(x << 2) == (x * 4)" if "x" has enough bits to hold the result.
 *
 * Note that this function is responsible for about one to five percent
 * of the processor use in normal conditions...
 */
static int mon_will_run(int m_idx)
{
	monster_type *m_ptr = &m_list[m_idx];

#ifdef ALLOW_TERROR

	u16b p_lev, m_lev;
	u16b p_chp, p_mhp;
	u16b m_chp, m_mhp;
	u32b p_val, m_val;

#endif

	/* Keep monsters from running too far away */
	if (m_ptr->cdis > MAX_SIGHT + 5) return (FALSE);

	/* Friends don't run away */
	if (is_friend(m_ptr) >= 0) return (FALSE);

	/* All "afraid" monsters will run away */
	if (m_ptr->monfear) return (TRUE);

#ifdef ALLOW_TERROR

	/* Nearby monsters will not become terrified */
	if (m_ptr->cdis <= 5) return (FALSE);

	/* Examine player power (level) */
	p_lev = p_ptr->lev;

	/* Examine monster power (level plus morale) */
	m_lev = m_ptr->level + (m_idx & 0x08) + 25;

	/* Optimize extreme cases below */
	if (m_lev > p_lev + 4) return (FALSE);
	if ((m_lev + 4 <= p_lev) && (randint(10) == 1) ) return (TRUE);

	/* Examine player health */
	p_chp = p_ptr->chp;
	p_mhp = p_ptr->mhp;

	/* Examine monster health */
	m_chp = m_ptr->hp;
	m_mhp = m_ptr->maxhp;

	/* Prepare to optimize the calculation */
	p_val = (p_lev * p_mhp) + (p_chp << 2);  /* div p_mhp */
	m_val = (m_lev * m_mhp) + (m_chp << 2);  /* div m_mhp */

	/* Strong players scare strong monsters
	 * Amy edit: but not all the damn time! */
	if ((p_val * m_mhp > m_val * p_mhp) && (randint(10) == 1) ) return (TRUE);

#endif

	/* Assume no terror */
	return (FALSE);
}




#ifdef MONSTER_FLOW

/*
* Choose the "best" direction for "flowing"
*
* Note that ghosts and rock-eaters are never allowed to "flow",
* since they should move directly towards the player.
*
* Prefer "non-diagonal" directions, but twiddle them a little
* to angle slightly towards the player's actual location.
*
* Allow very perceptive monsters to track old "spoor" left by
* previous locations occupied by the player.  This will tend
* to have monsters end up either near the player or on a grid
* recently occupied by the player (and left via "teleport").
*
* Note that if "smell" is turned on, all monsters get vicious.
*
* Also note that teleporting away from a location will cause
* the monsters who were chasing you to converge on that location
* as long as you are still near enough to "annoy" them without
* being close enough to chase directly.  I have no idea what will
* happen if you combine "smell" with low "aaf" values.
*/

#if 0
static bool get_moves_aux(int m_idx, int *yp, int *xp)
{
	int i, y, x, y1, x1, when = 0, cost = 999;

	cave_type *c_ptr;

	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	/* Monster flowing disabled */
	if (!flow_by_sound) return (FALSE);

	/* Monster can go through rocks */
	if (r_ptr->flags2 & (RF2_PASS_WALL)) return (FALSE);
	if (r_ptr->flags2 & (RF2_KILL_WALL)) return (FALSE);

	/* Monster location */
	y1 = m_ptr->fy;
	x1 = m_ptr->fx;

	/* Monster grid */
	c_ptr = &cave[y1][x1];

	/* The player is not currently near the monster grid */
	if (c_ptr->when < cave[p_ptr->py][p_ptr->px].when)
	{
		/* The player has never been near the monster grid */
		if (!c_ptr->when) return (FALSE);

		/* The monster is not allowed to track the player */
		if (!flow_by_smell) return (FALSE);
	}

	/* Monster is too far away to notice the player */
	if (c_ptr->cost > MONSTER_FLOW_DEPTH) return (FALSE);
	if (c_ptr->cost > r_ptr->aaf) return (FALSE);

	/* Hack -- Player can see us, run towards him */
	if (player_has_los_bold(y1, x1)) return (FALSE);

	/* Check nearby grids, diagonals first */
	for (i = 7; i >= 0; i--)
	{
		/* Get the location */
		y = y1 + ddy_ddd[i];
		x = x1 + ddx_ddd[i];

		/* Ignore illegal locations */
		if (!cave[y][x].when) continue;

		/* Ignore ancient locations */
		if (cave[y][x].when < when) continue;

		/* Ignore distant locations */
		if (cave[y][x].cost > cost) continue;

		/* Save the cost and time */
		when = cave[y][x].when;
		cost = cave[y][x].cost;

		/* Hack -- Save the "twiddled" location */
		(*yp) = p_ptr->py + 16 * ddy_ddd[i];
		(*xp) = p_ptr->px + 16 * ddx_ddd[i];
	}

	/* No legal move (?) */
	if (!when) return (FALSE);

	/* Success */
	return (TRUE);
}
#endif

/*
* Provide a location to flee to, but give the player a wide berth.
*
* A monster may wish to flee to a location that is behind the player,
* but instead of heading directly for it, the monster should "swerve"
* around the player so that he has a smaller chance of getting hit.
*/
static bool get_fear_moves_aux(int m_idx, int *yp, int *xp)
{
	int y, x, y1, x1, fy, fx, gy = 0, gx = 0;
	int when = 0, score = -1;
	int i;

	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	/* Monster flowing disabled */
	if (!flow_by_sound) return (FALSE);

	/* Monster location */
	fy = m_ptr->fy;
	fx = m_ptr->fx;

	/* Desired destination */
	y1 = fy - (*yp);
	x1 = fx - (*xp);

	/* The player is not currently near the monster grid */
	if (cave[fy][fx].when < cave[p_ptr->py][p_ptr->px].when)
	{
		/* No reason to attempt flowing */
		return (FALSE);
	}

	/* Monster is too far away to use flow information */
	if (cave[fy][fx].cost > MONSTER_FLOW_DEPTH) return (FALSE);
	if (cave[fy][fx].cost > r_ptr->aaf) return (FALSE);

	/* Check nearby grids, diagonals first */
	for (i = 7; i >= 0; i--)
	{
		int dis, s;

		/* Get the location */
		y = fy + ddy_ddd[i];
		x = fx + ddx_ddd[i];

		/* Ignore illegal locations */
		if (cave[y][x].when == 0) continue;

		/* Ignore ancient locations */
		if (cave[y][x].when < when) continue;

		/* Calculate distance of this grid from our destination */
		dis = distance(y, x, y1, x1);

		/* Score this grid */
		s = 5000 / (dis + 3) - 500 / (cave[y][x].cost + 1);

		/* No negative scores */
		if (s < 0) s = 0;

		/* Ignore lower scores */
		if (s < score) continue;

		/* Save the score and time */
		when = cave[y][x].when;
		score = s;

		/* Save the location */
		gy = y;
		gx = x;
	}

	/* No legal move (?) */
	if (!when) return (FALSE);

	/* Find deltas */
	(*yp) = fy - gy;
	(*xp) = fx - gx;

	/* Success */
	return (TRUE);
}

#endif /* MONSTER_FLOW */


/*
* Choose a "safe" location near a monster for it to run toward.
*
* A location is "safe" if it can be reached quickly and the player
* is not able to fire into it (it isn't a "clean shot").  So, this will
* cause monsters to "duck" behind walls.  Hopefully, monsters will also
* try to run towards corridor openings if they are in a room.
*
* This function may take lots of CPU time if lots of monsters are
* fleeing.
*
* Return TRUE if a safe location is available.
*/
static bool find_safety(int m_idx, int *yp, int *xp)
{
	monster_type *m_ptr = &m_list[m_idx];

	int fy = m_ptr->fy;
	int fx = m_ptr->fx;

	int y, x, d, dis;
	int gy = 0, gx = 0, gdis = 0;

	/* Start with adjacent locations, spread further */
	for (d = 1; d < 10; d++)
	{
		/* Check nearby locations */
		for (y = fy - d; y <= fy + d; y++)
		{
			for (x = fx - d; x <= fx + d; x++)
			{
				/* Skip illegal locations */
				if (!in_bounds(y, x)) continue;

				/* Skip locations in a wall */
				if (!cave_floor_bold(y, x)) continue;

				/* Check distance */
				if (distance(y, x, fy, fx) != d) continue;

				/* Check for "availability" (if monsters can flow) */
				if (flow_by_sound)
				{
					/* Ignore grids very far from the player */
					if (cave[y][x].when < cave[p_ptr->py][p_ptr->px].when) continue;

					/* Ignore too-distant grids */
					if (cave[y][x].cost > cave[fy][fx].cost + 2 * d) continue;
				}

				/* Check for absence of shot */
				if (!projectable(y, x, p_ptr->py, p_ptr->px))
				{
					/* Calculate distance from player */
					dis = distance(y, x, p_ptr->py, p_ptr->px);

					/* Remember if further than previous */
					if (dis > gdis)
					{
						gy = y;
						gx = x;
						gdis = dis;
					}
				}
			}
		}

		/* Check for success */
		if (gdis > 0)
		{
			/* Good location */
			(*yp) = fy - gy;
			(*xp) = fx - gx;

			/* Found safe place */
			return (TRUE);
		}
	}

	/* No safe place */
	return (FALSE);
}


/*
 * Choose a good hiding place near a monster for it to run toward.
 *
 * Pack monsters will use this to "ambush" the player and lure him out
 * of corridors into open space so they can swarm him.
 *
 * Return TRUE if a good location is available.
 */
static bool find_hiding(int m_idx, int *yp, int *xp)
{
	monster_type *m_ptr = &m_list[m_idx];

	int fy = m_ptr->fy;
	int fx = m_ptr->fx;

	int y, x, d, dis;
	int gy = 0, gx = 0, gdis = 999, min;

	/* Closest distance to get */
	min = distance(p_ptr->py, p_ptr->px, fy, fx) * 3 / 4 + 2;

	/* Start with adjacent locations, spread further */
	for (d = 1; d < 10; d++)
	{
		/* Check nearby locations */
		for (y = fy - d; y <= fy + d; y++)
		{
			for (x = fx - d; x <= fx + d; x++)
			{
				/* Skip illegal locations */
				if (!in_bounds(y, x)) continue;

				/* Skip locations in a wall */
				if (!cave_floor_bold(y, x)) continue;

				/* Check distance */
				if (distance(y, x, fy, fx) != d) continue;

				/* Check for hidden, available grid */
				if (!player_can_see_bold(y, x) && clean_shot(fy, fx, y, x))
				{
					/* Calculate distance from player */
					dis = distance(y, x, p_ptr->py, p_ptr->px);

					/* Remember if closer than previous */
					if (dis < gdis && dis >= min)
					{
						gy = y;
						gx = x;
						gdis = dis;
					}
				}
			}
		}

		/* Check for success */
		if (gdis < 999)
		{
			/* Good location */
			(*yp) = fy - gy;
			(*xp) = fx - gx;

			/* Found good place */
			return (TRUE);
		}
	}

	/* No good place */
	return (FALSE);
}


/* Find an appropriate corpse */
void find_corpse(monster_type *m_ptr, int *y, int *x)
{
	int k, last = -1;

	for (k = 0; k < max_o_idx; k++)
	{
		object_type *o_ptr = &o_list[k];
		monster_race *rt_ptr, *rt2_ptr;

		if (!o_ptr->k_idx) continue;

		if (o_ptr->tval != TV_CORPSE) continue;
		if ((o_ptr->sval != SV_CORPSE_CORPSE) && (o_ptr->sval != SV_CORPSE_SKELETON)) continue;

		rt_ptr = &r_info[o_ptr->pval2];

		/* Cannot incarnate into a higher level monster */
		if (rt_ptr->level > m_ptr->level) continue;

		/* Must be in LOS */
		if (!los(m_ptr->fy, m_ptr->fx, o_ptr->iy, o_ptr->ix)) continue;

		if (last != -1)
		{
			rt2_ptr = &r_info[o_list[last].pval2];
			if (rt_ptr->level > rt2_ptr->level) last = k;
			else continue;
		}
		else
		{
			last = k;
		}
	}

	/* Must be ok now */
	if (last != -1)
	{
		*y = o_list[last].iy;
		*x = o_list[last].ix;
	}
}

/*
 * Choose target
 */
static void get_target_monster(int m_idx)
{
	monster_type *m_ptr = &m_list[m_idx];
	int i, t = -1, d = 9999;

	/* Process the monsters (backwards) */
	for (i = m_max - 1; i >= 1; i--)
	{
		/* Access the monster */
		monster_type *t_ptr = &m_list[i];
		/* hack should call the function for ego monsters ... but no_target i not meant to be added by ego and it speeds up the code */
		monster_race *rt_ptr = &r_info[t_ptr->r_idx];
		int dd;

		/* Ignore "dead" monsters */
		if (!t_ptr->r_idx) continue;

		if (m_idx == i) continue;

		/* Cannot be targeted */
		if (rt_ptr->flags7 & RF7_NO_TARGET) continue;

		if (is_enemy(m_ptr, t_ptr) && (los(m_ptr->fy, m_ptr->fx, t_ptr->fy, t_ptr->fx) &&
		                               ((dd = distance(m_ptr->fy, m_ptr->fx, t_ptr->fy, t_ptr->fx)) < d)))
		{
			t = i;
			d = dd;
		}
	}
	/* Hack */
	if ((is_friend(m_ptr) < 0) && los(m_ptr->fy, m_ptr->fx, p_ptr->py, p_ptr->px) && (distance(m_ptr->fy, m_ptr->fx, p_ptr->py, p_ptr->px) < d)) t = 0;

	m_ptr->target = t;
}

/*
 * Choose "logical" directions for monster movement
 */
static bool get_moves(int m_idx, int *mm)
{
	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);

	int y, ay, x, ax;

	int move_val = 0;

	int y2 = p_ptr->py;
	int x2 = p_ptr->px;
	bool done = FALSE;

#if 0

#ifdef MONSTER_FLOW
	/* Flow towards the player */
	if (flow_by_sound)
	{
		/* Flow towards the player */
		(void)get_moves_aux(m_idx, &y2, &x2);
	}
#endif

	/* Extract the "pseudo-direction" */
	y = m_ptr->fy - y2;
	x = m_ptr->fx - x2;



#else

	/* Oups get nearer */
	if ((is_friend(m_ptr) > 0) && (m_ptr->cdis > p_ptr->pet_follow_distance))
	{
		y2 = p_ptr->py;
		x2 = p_ptr->px;
	}
	/* Use the target */
	else if (!m_ptr->target)
	{
		y2 = p_ptr->py;
		x2 = p_ptr->px;
	}
	else if (m_ptr->target > 0)
	{
		y2 = m_list[m_ptr->target].fy;
		x2 = m_list[m_ptr->target].fx;
	}

	/* Hack doppleganger confuses monsters(even pets) */
	if (doppleganger)
	{
		if (magik(70))
		{
			y2 = m_list[doppleganger].fy;
			x2 = m_list[doppleganger].fx;
		}
	}

	/* A possessor is not interrested in the player, it only wants a corpse */
	if (r_ptr->flags7 & RF7_POSSESSOR)
	{
		find_corpse(m_ptr, &y2, &x2);
	}

	/* Let quests redefine AI */
	if (r_ptr->flags7 & RF7_AI_SPECIAL)
	{
		if (process_hooks_ret(HOOK_MONSTER_AI, "dd", "(d)", m_idx))
		{
			y2 = process_hooks_return[0].num;
			x2 = process_hooks_return[1].num;
		}
	}

	if (m_idx == p_ptr->control)
	{
		if ((r_ptr->flags7 & RF7_AI_PLAYER) || magik(85))
		{
			if (distance(p_ptr->py, p_ptr->px, m_ptr->fy, m_ptr->fx) < 50)
			{
				y2 = m_ptr->fy + ddy[p_ptr->control_dir];
				x2 = m_ptr->fx + ddx[p_ptr->control_dir];
			}
		}
	}

	/* Extract the "pseudo-direction" */
	y = m_ptr->fy - y2;
	x = m_ptr->fx - x2;

	/* Tease the player */
	if (r_ptr->flags7 & RF7_AI_ANNOY)
	{
		if (distance(m_ptr->fy, m_ptr->fx, y2, x2) < 4)
		{
			y = -y;
			x = -x;
		}
	}

	/* Death orbs .. */
	if (r_ptr->flags2 & RF2_DEATH_ORB)
	{
		if (!los(m_ptr->fy, m_ptr->fx, y2, x2))
		{
			return (FALSE);
		}
	}

	if (!stupid_monsters && (is_friend(m_ptr) < 0))
	{
		int tx = x2, ty = y2;

		/*
		* Animal packs try to get the player out of corridors
		* (...unless they can move through walls -- TY)
		*/
		if ((r_ptr->flags1 & RF1_FRIENDS) &&
		                (r_ptr->flags3 & RF3_ANIMAL) &&
		                !((r_ptr->flags2 & (RF2_PASS_WALL)) ||
		                  (r_ptr->flags2 & (RF2_KILL_WALL))))
		{
			int i, room = 0;

			/* Count room grids next to player */
			for (i = 0; i < 8; i++)
			{
				/* Check grid */
				if (cave[ty + ddy_ddd[i]][tx + ddx_ddd[i]].info & (CAVE_ROOM))
				{
					/* One more room grid */
					room++;
				}
			}

			/* Not in a room and strong player */
			if ((room < 8) && (p_ptr->chp > ((p_ptr->mhp * 3) / 4)))
			{
				/* Find hiding place */
				if (find_hiding(m_idx, &y, &x)) done = TRUE;
			}
		}

		/* Monster groups try to surround the player */
		if (!done && (r_ptr->flags1 & RF1_FRIENDS))
		{
			int i;

			/* Find an empty square near the target to fill */
			for (i = 0; i < 8; i++)
			{
				/* Pick squares near target (semi-randomly) */
				y2 = ty + ddy_ddd[(m_idx + i) & 7];
				x2 = tx + ddx_ddd[(m_idx + i) & 7];

				/* Already there? */
				if ((m_ptr->fy == y2) && (m_ptr->fx == x2))
				{
					/* Attack the target */
					y2 = ty;
					x2 = tx;

					break;
				}

				/* Ignore filled grids */
				if (!cave_empty_bold(y2, x2)) continue;

				/* Try to fill this hole */
				break;
			}

			/* Extract the new "pseudo-direction" */
			y = m_ptr->fy - y2;
			x = m_ptr->fx - x2;

			/* Done */
			done = TRUE;
		}
	}

	/* Apply fear if possible and necessary */
	if ((stupid_monsters) || (is_friend(m_ptr) > 0))
	{
		if (mon_will_run(m_idx))
		{
			/* XXX XXX Not very "smart" */
			y = ( -y), x = ( -x);
		}
	}
	else
	{
		if (!done && mon_will_run(m_idx))
		{
			/* Try to find safe place */
			if (!find_safety(m_idx, &y, &x))
			{
				/* This is not a very "smart" method XXX XXX */
				y = ( -y);
				x = ( -x);
			}
			else
			{
				/* Attempt to avoid the player */
				if (flow_by_sound)
				{
					/* Adjust movement */
					(void)get_fear_moves_aux(m_idx, &y, &x);
				}
			}
		}
	}


	if (!stupid_monsters)
	{
		/* Check for no move */
		if (!x && !y) return (FALSE);
	}
#endif
	/* Extract the "absolute distances" */
	ax = ABS(x);
	ay = ABS(y);

	/* Do something weird */
	if (y < 0) move_val += 8;
	if (x > 0) move_val += 4;

	/* Prevent the diamond maneuvre */
	if (ay > (ax << 1))
	{
		move_val++;
		move_val++;
	}
	else if (ax > (ay << 1))
	{
		move_val++;
	}

	/* Extract some directions */
	switch (move_val)
	{
	case 0:
		mm[0] = 9;
		if (ay > ax)
		{
			mm[1] = 8;
			mm[2] = 6;
			mm[3] = 7;
			mm[4] = 3;
		}
		else
		{
			mm[1] = 6;
			mm[2] = 8;
			mm[3] = 3;
			mm[4] = 7;
		}
		break;
	case 1:
	case 9:
		mm[0] = 6;
		if (y < 0)
		{
			mm[1] = 3;
			mm[2] = 9;
			mm[3] = 2;
			mm[4] = 8;
		}
		else
		{
			mm[1] = 9;
			mm[2] = 3;
			mm[3] = 8;
			mm[4] = 2;
		}
		break;
	case 2:
	case 6:
		mm[0] = 8;
		if (x < 0)
		{
			mm[1] = 9;
			mm[2] = 7;
			mm[3] = 6;
			mm[4] = 4;
		}
		else
		{
			mm[1] = 7;
			mm[2] = 9;
			mm[3] = 4;
			mm[4] = 6;
		}
		break;
	case 4:
		mm[0] = 7;
		if (ay > ax)
		{
			mm[1] = 8;
			mm[2] = 4;
			mm[3] = 9;
			mm[4] = 1;
		}
		else
		{
			mm[1] = 4;
			mm[2] = 8;
			mm[3] = 1;
			mm[4] = 9;
		}
		break;
	case 5:
	case 13:
		mm[0] = 4;
		if (y < 0)
		{
			mm[1] = 1;
			mm[2] = 7;
			mm[3] = 2;
			mm[4] = 8;
		}
		else
		{
			mm[1] = 7;
			mm[2] = 1;
			mm[3] = 8;
			mm[4] = 2;
		}
		break;
	case 8:
		mm[0] = 3;
		if (ay > ax)
		{
			mm[1] = 2;
			mm[2] = 6;
			mm[3] = 1;
			mm[4] = 9;
		}
		else
		{
			mm[1] = 6;
			mm[2] = 2;
			mm[3] = 9;
			mm[4] = 1;
		}
		break;
	case 10:
	case 14:
		mm[0] = 2;
		if (x < 0)
		{
			mm[1] = 3;
			mm[2] = 1;
			mm[3] = 6;
			mm[4] = 4;
		}
		else
		{
			mm[1] = 1;
			mm[2] = 3;
			mm[3] = 4;
			mm[4] = 6;
		}
		break;
	case 12:
		mm[0] = 1;
		if (ay > ax)
		{
			mm[1] = 2;
			mm[2] = 4;
			mm[3] = 3;
			mm[4] = 7;
		}
		else
		{
			mm[1] = 4;
			mm[2] = 2;
			mm[3] = 7;
			mm[4] = 3;
		}
		break;
	}



	/* Wants to move... */
	return (TRUE);
}


int check_hit2(int power, int level, int ac)
{
	int i, k;

	/* Percentile dice */
	k = rand_int(100);

	/* Hack -- Always miss or hit */
	if (k < 10) return (k < 5);

	/* Calculate the "attack quality" */
	i = (power + (level * 3));

	/* Power and Level compete against Armor */
	if ((i > 0) && (randint(i) > ((ac * 3) / 4))) return (TRUE);

	/* Assume miss */
	return (FALSE);
}


/* Monster attacks monster */
static bool monst_attack_monst(int m_idx, int t_idx)
{
	monster_type *m_ptr = &m_list[m_idx], *t_ptr = &m_list[t_idx];
	monster_race *r_ptr = race_inf(m_ptr);
	monster_race *tr_ptr = race_inf(t_ptr);
	int ap_cnt;
	int ac, rlev, pt;
	char m_name[80], t_name[80];
	char ddesc[80], temp[80];
	bool blinked = FALSE, touched = FALSE;
	bool explode = FALSE;
	bool fear = FALSE;
	byte y_saver = t_ptr->fy;
	byte x_saver = t_ptr->fx;


	/* Not allowed to attack */
	if (r_ptr->flags1 & RF1_NEVER_BLOW) return FALSE;
	if (tr_ptr->flags7 & RF7_IM_MELEE) return FALSE;

	/* Total armor */
	ac = t_ptr->ac;

	/* Extract the effective monster level */
	rlev = ((m_ptr->level >= 1) ? m_ptr->level : 1);

	/* Get the monster name (or "it") */
	monster_desc(m_name, m_ptr, 0);

	/* Get the monster name (or "it") */
	monster_desc(t_name, t_ptr, 0);

	/* Get the "died from" information (i.e. "a kobold") */
	monster_desc(ddesc, m_ptr, 0x88);

	/* Assume no blink */
	blinked = FALSE;

	if (!(m_ptr->ml || t_ptr->ml))
	{
		monster_msg("You hear noise.");
	}

	/* Scan through all four blows */
	for (ap_cnt = 0; ap_cnt < 4; ap_cnt++)
	{
		bool visible = FALSE;
		bool obvious = FALSE;

		int power = 0;
		int damage = 0;

		cptr act = NULL;

		/* Extract the attack infomation */
		int effect = m_ptr->blow[ap_cnt].effect;
		int method = m_ptr->blow[ap_cnt].method;
		int d_dice = m_ptr->blow[ap_cnt].d_dice;
		int d_side = m_ptr->blow[ap_cnt].d_side;

		if (t_ptr == m_ptr) /* Paranoia */
		{
			if (wizard)
				monster_msg("Monster attacking self?");
			break;
		}

		/* Stop attacking if the target dies! */
		if (t_ptr->fx != x_saver || t_ptr->fy != y_saver)
			break;

		/* Hack -- no more attacks */
		if (!method) break;

		if (blinked) /* Stop! */
		{
			/* break; */
		}

		/* Extract visibility (before blink) */
		if (m_ptr->ml) visible = TRUE;

		/* Extract the attack "power" */
		switch (effect)
		{
		case RBE_HURT:
			power = 60;
			break;
		case RBE_POISON:
			power = 5;
			break;
		case RBE_UN_BONUS:
			power = 20;
			break;
		case RBE_UN_POWER:
			power = 15;
			break;
		case RBE_EAT_GOLD:
			power = 5;
			break;
		case RBE_EAT_ITEM:
			power = 5;
			break;
		case RBE_EAT_FOOD:
			power = 5;
			break;
		case RBE_EAT_LITE:
			power = 5;
			break;
		case RBE_ACID:
			power = 0;
			break;
		case RBE_ELEC:
			power = 10;
			break;
		case RBE_FIRE:
			power = 10;
			break;
		case RBE_COLD:
			power = 10;
			break;
		case RBE_BLIND:
			power = 2;
			break;
		case RBE_CONFUSE:
			power = 10;
			break;
		case RBE_TERRIFY:
			power = 10;
			break;
		case RBE_PARALYZE:
			power = 2;
			break;
		case RBE_LOSE_STR:
			power = 0;
			break;
		case RBE_LOSE_DEX:
			power = 0;
			break;
		case RBE_LOSE_CON:
			power = 0;
			break;
		case RBE_LOSE_INT:
			power = 0;
			break;
		case RBE_LOSE_WIS:
			power = 0;
			break;
		case RBE_LOSE_CHR:
			power = 0;
			break;
		case RBE_RANDOM:
			power = 0;
			break;
		case RBE_LOSE_ALL:
			power = 2;
			break;
		case RBE_SHATTER:
			power = 60;
			break;
		case RBE_EXP_10:
			power = 5;
			break;
		case RBE_EXP_20:
			power = 5;
			break;
		case RBE_EXP_40:
			power = 5;
			break;
		case RBE_EXP_80:
			power = 5;
			break;
		case RBE_DISEASE:
			power = 5;
			break;
		case RBE_TIME:
			power = 5;
			break;
		case RBE_CHAOS:
			power = 5;
			break;
		case RBE_SHARDS:
			power = 5;
			break;
		case RBE_ICE:
			power = 5;
			break;
		case RBE_WATER:
			power = 5;
			break;
		case RBE_PLASMA:
			power = 5;
			break;
		case RBE_DARK:
			power = 5;
			break;
		case RBE_AMEBA:
			power = 5;
			break;
		case RBE_VENOM:
			power = 5;
			break;
		case RBE_SOUND:
			power = 5;
			break;
		case RBE_INERTIA:
			power = 5;
			break;
		case RBE_NEXUS:
			power = 5;
			break;
		case RBE_ETHER:
			power = 5;
			break;
		case RBE_SANITY:
			power = 60;
			break;
		case RBE_HALLU:
			power = 10;
			break;
		case RBE_PARASITE:
			power = 5;
			break;
		case RBE_ABOMINATION:
			power = 20;
			break;
		case RBE_RAGNAROK:
			power = 60;
			break;
		}


		/* Monster hits*/
		if (!effect || check_hit2(power, rlev, ac))
		{
			/* Always disturbing */
			if (disturb_other && !p_ptr->nastytrap160) disturb(1, 0);

			/* Describe the attack method */
			switch (method)
			{
			case RBM_HIT:
				{
					act = "hits %s.";
					touched = TRUE;
					break;
				}

			case RBM_TOUCH:
				{
					act = "touches %s.";
					touched = TRUE;
					break;
				}

			case RBM_PUNCH:
				{
					act = "punches %s.";
					touched = TRUE;
					break;
				}

			case RBM_KICK:
				{
					act = "kicks %s.";
					touched = TRUE;
					break;
				}

			case RBM_CLAW:
				{
					act = "claws %s.";
					touched = TRUE;
					break;
				}

			case RBM_BITE:
				{
					act = "bites %s.";
					touched = TRUE;
					break;
				}

			case RBM_STING:
				{
					act = "stings %s.";
					touched = TRUE;
					break;
				}

			case RBM_FART:
			case RBM_FARTLOUD:
			case RBM_FARTQUIET:
				{
					act = "farts at %s.";
					break;
				}

			case RBM_BUTT:
				{
					act = "butts %s.";
					touched = TRUE;
					break;
				}

			case RBM_CRUSH:
				{
					act = "crushes %s.";
					touched = TRUE;
					break;
				}

			case RBM_ENGULF:
				{
					act = "engulfs %s.";
					touched = TRUE;
					break;
				}

			case RBM_CHARGE:
				{
					act = "charges %s.";
					touched = TRUE;
					break;
				}

			case RBM_CRAWL:
				{
					act = "crawls on %s.";
					touched = TRUE;
					break;
				}

			case RBM_DROOL:
				{
					act = "drools on %s.";
					touched = FALSE;
					break;
				}

			case RBM_SPIT:
				{
					act = "spits on %s.";
					touched = FALSE;
					break;
				}

			case RBM_EXPLODE:
				{
					act = "explodes.";
					explode = TRUE;
					touched = FALSE;
					break;
				}

			case RBM_GAZE:
				{
					act = "gazes at %s.";
					touched = FALSE;
					break;
				}

			case RBM_WAIL:
				{
					act = "wails at %s.";
					touched = FALSE;
					break;
				}

			case RBM_SPORE:
				{
					act = "releases spores at %s.";
					touched = FALSE;
					break;
				}

			case RBM_BEG:
				{
					act = "begs %s for money.";
					touched = FALSE;
					t_ptr->csleep = 0;
					break;
				}

			case RBM_INSULT:
				{
					act = "insults %s.";
					touched = FALSE;
					t_ptr->csleep = 0;
					break;
				}

			case RBM_MOAN:
				{
					act = "moans at %s.";
					touched = FALSE;
					t_ptr->csleep = 0;
					break;
				}

			case RBM_SHOW:
				{
					act = "sings to %s.";
					touched = FALSE;
					t_ptr->csleep = 0;
					break;
				}
			}

			/* Message */
			if (act)
			{
				strfmt(temp, act, t_name);
				if (m_ptr->ml || t_ptr->ml)
					monster_msg("%^s %s", m_name, temp);

			}

			/* Hack -- assume all attacks are obvious */
			obvious = TRUE;

			/* Roll out the damage */
			damage = damroll(d_dice, d_side);

			/* Hack need more punch against monsters */
			damage *= 3;

			pt = GF_MISSILE;

			/* Apply appropriate damage */
			switch (effect)
			{
			case 0:
				{
					damage = 0;
					pt = 0;
					break;
				}

			case RBE_HURT:
			case RBE_SANITY:
				{
					damage -= (damage * ((ac < 150) ? ac : 150) / 250);
					break;
				}

			case RBE_POISON:
			case RBE_DISEASE:
				{
					pt = GF_POIS;
					break;
				}

			case RBE_UN_BONUS:
			case RBE_UN_POWER:
			case RBE_ABOMINATION:
				{
					pt = GF_DISENCHANT;
					break;
				}

			case RBE_EAT_FOOD:
			case RBE_EAT_LITE:
				{
					pt = damage = 0;
					break;
				}

			case RBE_EAT_ITEM:
			case RBE_EAT_GOLD:
				{
					pt = damage = 0;
					if (randint(2) == 1) blinked = TRUE;
					break;
				}

			case RBE_ACID:
				{
					pt = GF_ACID;
					break;
				}

			case RBE_ELEC:
				{
					pt = GF_ELEC;
					break;
				}

			case RBE_FIRE:
				{
					pt = GF_FIRE;
					break;
				}

			case RBE_COLD:
				{
					pt = GF_COLD;
					break;
				}

			case RBE_BLIND:
				{
					break;
				}

			case RBE_HALLU:
			case RBE_CONFUSE:
				{
					pt = GF_CONFUSION;
					break;
				}

			case RBE_TERRIFY:
				{
					pt = GF_TURN_ALL;
					break;
				}

			case RBE_PARALYZE:
				{
					pt = GF_OLD_SLEEP;  /* sort of close... */
					break;
				}

			case RBE_LOSE_STR:
			case RBE_LOSE_INT:
			case RBE_LOSE_WIS:
			case RBE_LOSE_DEX:
			case RBE_LOSE_CON:
			case RBE_LOSE_CHR:
			case RBE_LOSE_ALL:
			case RBE_PARASITE:
			case RBE_RANDOM:
				{
					break;
				}
			case RBE_RAGNAROK:
				{
					if (randint(64) == 1) ragnarok();
					break;
				}
			case RBE_SHATTER:
				{
					if (damage > 23)
					{
						/* Prevent destruction of quest levels and town */
						if (!is_quest(dun_level) || (is_quest(dun_level) == QUEST_RANDOM))
							earthquake(m_ptr->fy, m_ptr->fx, 8);
					}
					break;
				}
			case RBE_EXP_10:
			case RBE_EXP_20:
			case RBE_EXP_40:
			case RBE_EXP_80:
				{
					pt = GF_NETHER;
					break;
				}
			case RBE_TIME:
				{
					pt = GF_TIME;
					break;
				}
			case RBE_CHAOS:
				{
					pt = GF_CHAOS;
					break;
				}
			case RBE_SHARDS:
				{
					pt = GF_SHARDS;
					break;
				}
			case RBE_INERTIA:
				{
					pt = GF_INERTIA;
					break;
				}
			case RBE_NEXUS:
				{
					pt = GF_NEXUS;
					break;
				}
			case RBE_ETHER:
				{
					pt = GF_ETHER;
					break;
				}
			case RBE_ICE:
				{
					pt = GF_ICE;
					break;
				}
			case RBE_WATER:
				{
					pt = GF_WATER;
					break;
				}
			case RBE_PLASMA:
				{
					pt = GF_PLASMA;
					break;
				}
			case RBE_DARK:
				{
					pt = GF_DARK;
					break;
				}
			case RBE_AMEBA:
				{
					pt = GF_AMOEBAE;
					break;
				}
			case RBE_VENOM:
				{
					pt = GF_UNBREATH;
					break;
				}
			case RBE_SOUND:
				{
					pt = GF_SOUND;
					break;
				}
			default:
				{
					pt = 0;
					break;
				}
			}

			if (pt)
			{
				/* Do damage if not exploding */
				if (!explode)
				{
					project(m_idx, 0, t_ptr->fy, t_ptr->fx,
					        (pt == GF_OLD_SLEEP ? m_ptr->level : damage), pt, PROJECT_KILL | PROJECT_STOP);
				}

				if (touched)
				{
					/* Aura fire */
					if ((tr_ptr->flags2 & RF2_AURA_FIRE) &&
					                !(r_ptr->flags3 & RF3_IM_FIRE))
					{
						if (m_ptr->ml || t_ptr->ml)
						{
							blinked = FALSE;
							monster_msg("%^s is suddenly very hot!", m_name);
							if (t_ptr->ml)
								tr_ptr->r_flags2 |= RF2_AURA_FIRE;
						}
						project(t_idx, 0, m_ptr->fy, m_ptr->fx,
						        damroll (1 + ((t_ptr->level) / 26),
						                 1 + ((t_ptr->level) / 17)),
						        GF_FIRE, PROJECT_KILL | PROJECT_STOP);
					}

					/* Aura elec */
					if ((tr_ptr->flags2 & (RF2_AURA_ELEC)) && !(r_ptr->flags3 & (RF3_IM_ELEC)))
					{
						if (m_ptr->ml || t_ptr->ml)
						{
							blinked = FALSE;
							monster_msg("%^s gets zapped!", m_name);
							if (t_ptr->ml)
								tr_ptr->r_flags2 |= RF2_AURA_ELEC;
						}
						project(t_idx, 0, m_ptr->fy, m_ptr->fx,
						        damroll (1 + ((t_ptr->level) / 26),
						                 1 + ((t_ptr->level) / 17)),
						        GF_ELEC, PROJECT_KILL | PROJECT_STOP);
					}

				}
			}
		}

		/* Monster missed player */
		else
		{
			/* Analyze failed attacks */
			switch (method)
			{
			case RBM_HIT:
			case RBM_TOUCH:
			case RBM_PUNCH:
			case RBM_KICK:
			case RBM_CLAW:
			case RBM_BITE:
			case RBM_STING:
			case RBM_BUTT:
			case RBM_CRUSH:
			case RBM_ENGULF:
			case RBM_CHARGE:
				{
					/* Visible monsters */
					if (m_ptr->ml)
					{
						/* Disturbing */
						disturb(1, 0);

						/* Message */
						monster_msg("%^s misses %s.", m_name, t_name);
					}

					break;
				}
			}
		}


		/* Analyze "visible" monsters only */
		if (visible)
		{
			/* Count "obvious" attacks (and ones that cause damage) */
			if (obvious || damage || (r_ptr->r_blows[ap_cnt] > 10))
			{
				/* Count attacks of this type */
				if (r_ptr->r_blows[ap_cnt] < MAX_UCHAR)
				{
					r_ptr->r_blows[ap_cnt]++;
				}
			}
		}
	}

	if (explode)
	{
		sound(SOUND_EXPLODE);
		mon_take_hit_mon(m_idx, m_idx, m_ptr->hp + 1, &fear, " explodes into tiny shreds.");

		blinked = FALSE;
	}


	/* Blink away */
	if (blinked)
	{
		if (m_ptr->ml)
		{
			monster_msg("The thief flees laughing!");
		}
		else
		{
			monster_msg("You hear laughter!");
		}

		teleport_away(m_idx, MAX_SIGHT * 2 + 5);
	}

	return TRUE;
}


/*
 * Hack -- local "player stealth" value (see below)
 */
static u32b noise = 0L;

/* Determine whether the player is invisible to a monster */
static bool player_invis(monster_type * m_ptr)
{
	s16b inv, mlv;
	monster_race *r_ptr = race_inf(m_ptr);

	inv = p_ptr->invis;

	mlv = (s16b) m_ptr->level;

	if (r_ptr->flags3 & RF3_NO_SLEEP)
		mlv += 10;
	if (r_ptr->flags3 & RF3_DRAGON)
		mlv += 20;
	if (r_ptr->flags3 & RF3_UNDEAD)
		mlv += 15;
	if (r_ptr->flags3 & RF3_DEMON)
		mlv += 15;
	if (r_ptr->flags3 & RF3_ANIMAL)
		mlv += 15;
	if (r_ptr->flags3 & RF3_ORC)
		mlv -= 15;
	if (r_ptr->flags3 & RF3_TROLL)
		mlv -= 10;
	if (r_ptr->flags2 & RF2_STUPID)
		mlv /= 2;
	if (r_ptr->flags2 & RF2_SMART)
		mlv = (mlv * 5) / 4;
	if (m_ptr->mflag & MFLAG_QUEST)
		inv = 0;
	if (r_ptr->flags2 & RF2_INVISIBLE)
		inv = 0;
	if (m_ptr->mflag & MFLAG_CONTROL)
		inv = 0;
	if (mlv < 1)
		mlv = 1;
	return (inv >= randint(mlv*2));
}

/*
 * Process a monster
 *
 * The monster is known to be within 100 grids of the player
 *
 * In several cases, we directly update the monster lore
 *
 * Note that a monster is only allowed to "reproduce" if there
 * are a limited number of "reproducing" monsters on the current
 * level.  This should prevent the level from being "swamped" by
 * reproducing monsters.  It also allows a large mass of mice to
 * prevent a louse from multiplying, but this is a small price to
 * pay for a simple multiplication method.
 *
 * XXX Monster fear is slightly odd, in particular, monsters will
 * fixate on opening a door even if they cannot open it.  Actually,
 * the same thing happens to normal monsters when they hit a door
 *
 * XXX XXX XXX In addition, monsters which *cannot* open or bash
 * down a door will still stand there trying to open it...
 *
 * XXX Technically, need to check for monster in the way
 * combined with that monster being in a wall (or door?)
 *
 * A "direction" of "5" means "pick a random direction".
 */
static void process_monster(int m_idx, bool is_frien)
{
	monster_type *m_ptr = &m_list[m_idx];
	monster_race *r_ptr = race_inf(m_ptr);
	cave_type *c_ptr = &cave[m_ptr->fy][m_ptr->fx];

	int i, d, oy, ox, ny, nx;

	int mm[8];

	monster_type *y_ptr;

	bool do_turn;
	bool do_move;
	bool do_view;

	bool did_open_door;
	bool did_bash_door;
	bool did_take_item;
	bool did_kill_item;
	bool did_move_body;
	bool did_kill_body;
	bool did_pass_wall;
	bool did_kill_wall;
	bool gets_angry = FALSE;
	bool inv;
	bool xxx = FALSE;

	inv = player_invis(m_ptr);

	if (r_ptr->flags9 & RF9_DOPPLEGANGER) doppleganger = m_idx;

	/* Handle "bleeding" */
	if (m_ptr->bleeding)
	{
		int d = 1 + (m_ptr->maxhp / 50);
		if (d > m_ptr->bleeding) d = m_ptr->bleeding;

		/* Exit if the monster dies */
		if (mon_take_hit(m_idx, d, &xxx, " bleeds to death.")) return;

		/* Hack -- Recover from bleeding */
		if (m_ptr->bleeding > d)
		{
			/* Recover somewhat */
			m_ptr->bleeding -= d;
		}

		/* Fully recover */
		else
		{
			/* Recover fully */
			m_ptr->bleeding = 0;

			/* Message if visible */
			if (m_ptr->ml)
			{
				char m_name[80];

				/* Get the monster name */
				monster_desc(m_name, m_ptr, 0);

				/* Dump a message */
				msg_format("%^s is no longer bleeding.", m_name);

				/* Hack -- Update the health bar */
				if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);
			}
		}
	}

	/* Handle temporary locomotion, by Amy */

	if (m_ptr->canlocomote)
	{
		m_ptr->canlocomote--;
		if (m_ptr->canlocomote < 0) m_ptr->canlocomote = 0; /* fail safe */
	}

	/* Handle slowness, by Amy because it's dumb if slowed monsters never un-slow
	 * this still carries the problem that if a monster is slowed down considerably, it'll rarely get a turn and therefore rarely run this code... */
	if (m_ptr->mspeed < r_ptr->speed)
	{
		if (magik(5) || ((r_ptr->flags1 & (RF1_UNIQUE)) && magik(20)) ) {
			m_ptr->mspeed = r_ptr->speed;

			/* Message if visible */
			if (m_ptr->ml)
			{
				char m_name[80];

				/* Get the monster name */
				monster_desc(m_name, m_ptr, 0);

				msg_format("%^s is no longer slowed.", m_name);
			}
		}
	}

	/* Handle "poisoned" */
	if (m_ptr->poisoned)
	{
		int d = (m_ptr->poisoned) / 10;
		if (d < 1) d = 1;

		/* Exit if the monster dies */
		if (mon_take_hit(m_idx, d, &xxx, " dies of poison.")) return;

		/* Hack -- Recover from bleeding */
		if (m_ptr->poisoned > d)
		{
			/* Recover somewhat */
			m_ptr->poisoned -= d;
		}

		/* Fully recover */
		else
		{
			/* Recover fully */
			m_ptr->poisoned = 0;

			/* Message if visible */
			if (m_ptr->ml)
			{
				char m_name[80];

				/* Get the monster name */
				monster_desc(m_name, m_ptr, 0);

				/* Dump a message */
				msg_format("%^s is no longer poisoned.", m_name);

				/* Hack -- Update the health bar */
				if (health_who == m_idx) p_ptr->redraw |= (PR_HEALTH);
			}
		}
	}

	/* Handle "sleep" */
	if (m_ptr->csleep)
	{
		u32b notice = 0;

		/* Hack -- handle non-aggravation */
		if (!p_ptr->aggravate) notice = rand_int(1024);

		/* Hack -- See if monster "notices" player */
		if ((notice * notice * notice) <= noise)
		{
			/* Hack -- amount of "waking" */
			int d = 1;

			/* Wake up faster near the player */
			if (m_ptr->cdis < 50) d = (100 / m_ptr->cdis);

			/* Hack -- handle aggravation */
			if (p_ptr->aggravate) d = m_ptr->csleep;

			/* Still asleep */
			if (m_ptr->csleep > d)
			{
				/* Monster wakes up "a little bit" */
				m_ptr->csleep -= d;

				/* Notice the "not waking up" */
				if (m_ptr->ml)
				{
					/* Hack -- Count the ignores */
					if (r_ptr->r_ignore < MAX_UCHAR)
					{
						r_ptr->r_ignore++;
					}
				}
			}

			/* Just woke up */
			else
			{
				/* Reset sleep counter */
				m_ptr->csleep = 0;

				/* Notice the "waking up" */
				if (m_ptr->ml)
				{
					char m_name[80];

					/* Acquire the monster name */
					monster_desc(m_name, m_ptr, 0);

					/* Dump a message */
					msg_format("%^s wakes up.", m_name);

					/* Hack -- Count the wakings */
					if (r_ptr->r_wake < MAX_UCHAR)
					{
						r_ptr->r_wake++;
					}
				}
			}
		}

		/* Still sleeping */
		if (m_ptr->csleep) return;
	}


	/* Handle "stun" */
	if (m_ptr->stunned)
	{
		int d = 1;

		/* Make a "saving throw" against stun; edit by Amy: high-level monsters shouldn't automatically unstun! */
		if ( (randint(10) != 1) && (rand_int(5000) <= (m_ptr->level * m_ptr->level) ) )
		{
			int unstunamount = 5 + (m_ptr->level * 10);
			if (unstunamount > 1) unstunamount = randint(unstunamount);

			/* Recover fully if the monster-level-based random number is high enough */
			if (unstunamount > m_ptr->stunned) d = m_ptr->stunned;
			else d = unstunamount;
		}

		/* Hack -- Recover from stun */
		if (m_ptr->stunned > d)
		{
			/* Recover somewhat */
			m_ptr->stunned -= d;
		}

		/* Fully recover */
		else
		{
			/* Recover fully */
			m_ptr->stunned = 0;

			/* Message if visible */
			if (m_ptr->ml)
			{
				char m_name[80];

				/* Acquire the monster name */
				monster_desc(m_name, m_ptr, 0);

				/* Dump a message */
				msg_format("%^s is no longer stunned.", m_name);
			}
		}

		/* Still stunned */
		if (m_ptr->stunned) return;
	}


	/* Handle confusion */
	if (m_ptr->confused)
	{
		/* Amount of "boldness" */
		int d = randint(m_ptr->level / 10 + 1);

		/* Still confused */
		if (m_ptr->confused > d)
		{
			/* Reduce the confusion */
			m_ptr->confused -= d;
		}

		/* Recovered */
		else
		{
			/* No longer confused */
			m_ptr->confused = 0;

			/* Message if visible */
			if (m_ptr->ml)
			{
				char m_name[80];

				/* Acquire the monster name */
				monster_desc(m_name, m_ptr, 0);

				/* Dump a message */
				msg_format("%^s is no longer confused.", m_name);
			}
		}
	}

	/* No one wants to be your friend if you're aggravating... unless you also have peacekeeping (by Amy) */
	if ((m_ptr->status > MSTATUS_NEUTRAL) && (m_ptr->status < MSTATUS_COMPANION) && !(p_ptr->plr_peacekeep) && (p_ptr->aggravate) && !(r_ptr->flags7 & RF7_PET))
		gets_angry = TRUE;

	/* Paranoia... no friendly uniques outside wizard mode -- TY
	 * Amy edit: but if you have peacekeeping, it's allowed */
	if ((m_ptr->status > MSTATUS_NEUTRAL) && !(p_ptr->plr_peacekeep) &&
			(m_ptr->status < MSTATUS_COMPANION) && !(wizard) &&
	            (r_ptr->flags1 & (RF1_UNIQUE)) && !(r_ptr->flags7 & RF7_PET))
		gets_angry = TRUE;

	if (gets_angry)
	{
		char m_name[80];
		monster_desc(m_name, m_ptr, 0);
		switch (is_friend(m_ptr))
		{
		case 1:
			msg_format("%^s suddenly becomes hostile!", m_name);
			change_side(m_ptr);
			break;
		}
	}

	/* Handle "fear" */
	if (m_ptr->monfear)
	{
		/* Amount of "boldness" */
		int d = randint(m_ptr->level / 10 + 1);

		/* Still afraid */
		if (m_ptr->monfear > d)
		{
			/* Reduce the fear */
			m_ptr->monfear -= d;
		}

		/* Recover from fear, take note if seen */
		else
		{
			/* No longer afraid */
			m_ptr->monfear = 0;

			/* Visual note */
			if (m_ptr->ml)
			{
				char m_name[80];
				char m_poss[80];

				/* Acquire the monster name/poss */
				monster_desc(m_name, m_ptr, 0);
				monster_desc(m_poss, m_ptr, 0x22);

				/* Dump a message */
				msg_format("%^s recovers %s courage.", m_name, m_poss);
			}
		}
	}

	/* Get the origin */
	oy = m_ptr->fy;
	ox = m_ptr->fx;

	/* Attempt to "multiply" if able and allowed */
	if ((r_ptr->flags4 & (RF4_MULTIPLY)) && (m_ptr->status < MSTATUS_FRIEND) && (num_repro < MAX_REPRO))
	{
		if (ai_multiply(m_idx)) return;
	}

	/* but a lot less if the monster is on your side; this is called "game balance", a concept that's alien to many players :-P --Amy */
	if ((r_ptr->flags4 & (RF4_MULTIPLY)) && (m_ptr->status >= MSTATUS_FRIEND) && (num_repro < (MAX_REPRO / 5)))
	{
		if (ai_multiply(m_idx)) return;
	}

	if (p_ptr->nastytrap78 && (m_ptr->status < MSTATUS_FRIEND) && (r_ptr->flags4 & (RF4_MULTIPLY)) && (num_repro < (MAX_REPRO * 2) ))
	{
		if (ai_multiply(m_idx)) return;
	}

	if (speak_unique)
	{
		if (randint(SPEAK_CHANCE) == 1)
		{
			if (player_has_los_bold(oy, ox) && (r_ptr->flags2 & RF2_CAN_SPEAK))
			{
				char m_name[80];
				char monmessage[150];

				/* Acquire the monster name/poss */
				if (m_ptr->ml)
					monster_desc(m_name, m_ptr, 0);
				else
					strcpy(m_name, "It");

				/* xtra_line function by Matt Graham--allow uniques to */
				/* say "unique" things based on their monster index.   */
				/* Try for the unique's lines in "monspeak.txt" first. */
				/* 0 is SUCCESS, of course....                         */

				if (!process_hooks(HOOK_MON_SPEAK, "(d,s)", m_idx, m_name))
				{
					if (get_xtra_line("monspeak.txt", m_ptr, monmessage) != 0)
					{
						/* Get a message from old defaults if new don't work */

						if (is_friend(m_ptr) > 0)
							get_rnd_line("speakpet.txt", monmessage);
						else if (m_ptr->monfear)
							get_rnd_line("monfear.txt", monmessage);
						else
							get_rnd_line("bravado.txt", monmessage);
					}
					msg_format("%^s %s", m_name, monmessage);
				}
			}
		}
	}

	/* Need a new target ? */
	if ((m_ptr->target == -1) || magik(10)) get_target_monster(m_idx);


	/* Attempt to cast a spell */
	if (make_attack_spell(m_idx)) return;

	/*
	 * Attempt to cast a spell at an enemy other than the player
	 * (may slow the game a smidgeon, but I haven't noticed.)
	 */
	hack_message_pain_may_silent = TRUE;
	if (monst_spell_monst(m_idx))
	{
		hack_message_pain_may_silent = FALSE;
		return;
	}
	hack_message_pain_may_silent = FALSE;


	/* Hack -- Assume no movement */
	mm[0] = mm[1] = mm[2] = mm[3] = 0;
	mm[4] = mm[5] = mm[6] = mm[7] = 0;

	/* Confused -- 100% random
	 * Amy: also those fucking neutral creatures since it's SOOOOOOOOOO turbo annoying if they just keep getting in the way!
       * feeler gauges nastytrap means monsters always follow you, including neutral ones and those that may move randomly
	 * in masochist mode those stupid neutral monsters behave like in vanilla, i.e. follow you all the damn time */
	if (m_ptr->confused || ((m_ptr->status == MSTATUS_NEUTRAL) && !p_ptr->maso_mode && !p_ptr->nastytrap142) || (inv == TRUE && m_ptr->target == 0))
	{
		/* Try four "random" directions */
		mm[0] = mm[1] = mm[2] = mm[3] = 5;
	}

	/* 75% random movement */
	else if ((r_ptr->flags1 & (RF1_RAND_50)) &&
	                (r_ptr->flags1 & (RF1_RAND_25)) &&
	                (rand_int(100) < 75) && !p_ptr->nastytrap142)
	{
		/* Memorize flags */
		if (m_ptr->ml) r_ptr->r_flags1 |= (RF1_RAND_50);
		if (m_ptr->ml) r_ptr->r_flags1 |= (RF1_RAND_25);

		/* Try four "random" directions */
		mm[0] = mm[1] = mm[2] = mm[3] = 5;
	}

	/* 50% random movement */
	else if ((r_ptr->flags1 & (RF1_RAND_50)) &&
	                (rand_int(100) < 50) && !p_ptr->nastytrap142)
	{
		/* Memorize flags */
		if (m_ptr->ml) r_ptr->r_flags1 |= (RF1_RAND_50);

		/* Try four "random" directions */
		mm[0] = mm[1] = mm[2] = mm[3] = 5;
	}

	/* 25% random movement */
	else if ((r_ptr->flags1 & (RF1_RAND_25)) &&
	                (rand_int(100) < 25) && !p_ptr->nastytrap142)
	{
		/* Memorize flags */
		if (m_ptr->ml) r_ptr->r_flags1 |= (RF1_RAND_25);

		/* Try four "random" directions */
		mm[0] = mm[1] = mm[2] = mm[3] = 5;
	}

	/* Normal movement */
	else
	{
		if (stupid_monsters)
		{
			/* Logical moves */
			get_moves(m_idx, mm);
		}
		else
		{
			/* Logical moves, may do nothing */
			if (!get_moves(m_idx, mm)) return;
		}
	}

	/* Paranoia -- quest code could delete it */
	if (!c_ptr->m_idx) return;

	/* Assume nothing */
	do_turn = FALSE;
	do_move = FALSE;
	do_view = FALSE;

	/* Assume nothing */
	did_open_door = FALSE;
	did_bash_door = FALSE;
	did_take_item = FALSE;
	did_kill_item = FALSE;
	did_move_body = FALSE;
	did_kill_body = FALSE;
	did_pass_wall = FALSE;
	did_kill_wall = FALSE;


	/* Take a zero-terminated array of "directions" */
	for (i = 0; mm[i]; i++)
	{
		/* Get the direction */
		d = mm[i];

		/* Hack -- allow "randomized" motion */
		if (d == 5) d = ddd[rand_int(8)];

		/* Get the destination */
		ny = oy + ddy[d];
		nx = ox + ddx[d];

		/* Access that cave grid */
		c_ptr = &cave[ny][nx];

		/* Access that cave grid's contents */
		y_ptr = &m_list[c_ptr->m_idx];


		/* Floor is open? */
		if (cave_floor_bold(ny, nx))
		{
			/* Go ahead and move */
			do_move = TRUE;
		}

		/* Floor is trapped? */
		else if (c_ptr->feat == FEAT_MON_TRAP)
		{
			/* Go ahead and move */
			do_move = TRUE;
		}

		/* Hack -- check for Glyph of Warding */
		if ((c_ptr->feat == FEAT_GLYPH) &&
		                !(r_ptr->flags1 & RF1_NEVER_BLOW))
		{
			/* Assume no move allowed */
			do_move = FALSE;

			/* Break the ward */
			if (randint(BREAK_GLYPH) < m_ptr->level)
			{
				/* Describe observable breakage */
				if (c_ptr->info & CAVE_MARK)
				{
					msg_print("The rune of protection is broken!");
				}

				/* Forget the rune */
				c_ptr->info &= ~(CAVE_MARK);

				/* Break the rune */
				place_floor(ny, nx);

				/* Allow movement */
				do_move = TRUE;
			}
		}

		/* Hack -- trees are obstacle */
		else if ((cave[ny][nx].feat == FEAT_TREES) && (r_ptr->flags9 & RF9_KILL_TREES))
		{
			do_move = TRUE;

			/* Forget the tree */
			c_ptr->info &= ~(CAVE_MARK);

			/* Notice */
			cave_set_feat(ny, nx, FEAT_GRASS);
		}

		/* Hack -- player 'in' wall */
		else if ((ny == p_ptr->py) && (nx == p_ptr->px))
		{
			do_move = TRUE;
		}

		else if (c_ptr->m_idx)
		{
			/* Possibly a monster to attack */
			do_move = TRUE;
		}

		/* Some monsters can fly */
		else if ((f_info[c_ptr->feat].flags1 & FF1_CAN_CLIMB) && (r_ptr->flags7 & (RF7_CAN_FLY)))
		{
			/* Pass through mountains --Amy */
			/* must come before FF1_PERMANENT because mountain chains are flagged as permanent... */
			do_move = TRUE;
		}

		/* Permanent wall */
		else if (f_info[c_ptr->feat].flags1 & FF1_PERMANENT)
		{
			/* Nothing */
		}


		/* Some monsters can fly */
		else if ((f_info[c_ptr->feat].flags1 & FF1_CAN_LEVITATE) && (r_ptr->flags7 & (RF7_CAN_FLY)))
		{
			/* Pass through walls/doors/rubble */
			do_move = TRUE;
		}

		/* Some monsters can fly */
		else if ((f_info[c_ptr->feat].flags1 & FF1_CAN_FLY) && (r_ptr->flags7 & (RF7_CAN_FLY)))
		{
			/* Pass through trees/... */
			do_move = TRUE;
		}

		/* Monster moves through walls (and doors) */
		else if ((f_info[c_ptr->feat].flags1 & FF1_CAN_PASS) && (r_ptr->flags2 & (RF2_PASS_WALL)))
		{
			/* Pass through walls/doors/rubble */
			do_move = TRUE;

			/* Monster went through a wall */
			did_pass_wall = TRUE;
		}

		/* Monster destroys walls (and doors) */
		else if ((f_info[c_ptr->feat].flags1 & FF1_CAN_PASS) && (r_ptr->flags2 & (RF2_KILL_WALL)))
		{
			/* Eat through walls/doors/rubble */
			do_move = TRUE;

			/* Monster destroyed a wall */
			did_kill_wall = TRUE;

			if (randint(GRINDNOISE) == 1)
			{
				msg_print("There is a grinding sound.");
			}

			/* Forget the wall */
			c_ptr->info &= ~(CAVE_MARK);

			/* Notice */
			cave_set_feat(ny, nx, FEAT_FLOOR);

			/* Note changes to viewable region */
			if (player_has_los_bold(ny, nx)) do_view = TRUE;
		}

		/* Monster moves through walls (and doors) */
		else if ((f_info[c_ptr->feat].flags1 & FF1_CAN_PASS) && (r_ptr->flags2 & (RF2_PASS_WALL)))
		{
			/* Pass through walls/doors/rubble */
			do_move = TRUE;

			/* Monster went through a wall */
			did_pass_wall = TRUE;
		}

		/* Monster moves through webs */
		else if ((f_info[c_ptr->feat].flags1 & FF1_WEB) &&
		                (r_ptr->flags7 & RF7_SPIDER))
		{
			/* Pass through webs */
			do_move = TRUE;
		}

		/* Handle doors and secret doors */
		else if (((c_ptr->feat >= FEAT_DOOR_HEAD) &&
		                (c_ptr->feat <= FEAT_DOOR_TAIL)) ||
		                (c_ptr->feat == FEAT_SECRET))
		{
			bool may_bash = TRUE;

			/* Take a turn */
			do_turn = TRUE;

			if ((r_ptr->flags2 & (RF2_OPEN_DOOR)) &&
			                ((is_friend(m_ptr) <= 0) || p_ptr->pet_open_doors))
			{
				/* Closed doors and secret doors */
				if ((c_ptr->feat == FEAT_DOOR_HEAD) ||
				                (c_ptr->feat == FEAT_SECRET))
				{
					/* The door is open */
					did_open_door = TRUE;

					/* Do not bash the door */
					may_bash = FALSE;
				}

				/* Locked doors (not jammed) */
				else if (c_ptr->feat < FEAT_DOOR_HEAD + 0x08)
				{
					int k;

					/* Door power */
					k = ((c_ptr->feat - FEAT_DOOR_HEAD) & 0x07);

#if 0
					/* XXX XXX XXX Old test (pval 10 to 20) */
					if (randint((m_ptr->hp + 1) * (50 + o_ptr->pval)) <
					                40 * (m_ptr->hp - 10 - o_ptr->pval));
#endif

					/* Try to unlock it XXX XXX XXX */
					if (rand_int(m_ptr->hp / 10) > k)
					{
						/* Unlock the door */
						cave_set_feat(ny, nx, FEAT_DOOR_HEAD + 0x00);

						/* Do not bash the door */
						may_bash = FALSE;
					}
				}
			}

			/* Stuck doors -- attempt to bash them down if allowed */
			if (may_bash && (r_ptr->flags2 & RF2_BASH_DOOR) &&
			                ((is_friend(m_ptr) <= 0) || p_ptr->pet_open_doors))
			{
				int k;

				/* Door power */
				k = ((c_ptr->feat - FEAT_DOOR_HEAD) & 0x07);

#if 0
				/* XXX XXX XXX Old test (pval 10 to 20) */
				if (randint((m_ptr->hp + 1) * (50 + o_ptr->pval)) <
				                40 * (m_ptr->hp - 10 - o_ptr->pval));
#endif

				/* Attempt to Bash XXX XXX XXX */
				if (rand_int(m_ptr->hp / 10) > k)
				{
					/* Message */
					msg_print("You hear a door burst open!");

					/* Disturb (sometimes) */
					if (disturb_minor && !p_ptr->nastytrap160) disturb(0, 0);

					/* The door was bashed open */
					did_bash_door = TRUE;

					/* Hack -- fall into doorway */
					do_move = TRUE;
				}
			}


			/* Deal with doors in the way */
			if (did_open_door || did_bash_door)
			{
				/* It's no longer hidden */
				cave[ny][nx].mimic = 0;

				/* Break down the door */
				if (did_bash_door && (rand_int(100) < 50))
				{
					cave_set_feat(ny, nx, FEAT_BROKEN);
				}

				/* Open the door */
				else
				{
					cave_set_feat(ny, nx, FEAT_OPEN);
				}

				/* Handle viewable doors */
				if (player_has_los_bold(ny, nx)) do_view = TRUE;
			}
		}
		else if (do_move && (c_ptr->feat == FEAT_MINOR_GLYPH)
		                && !(r_ptr->flags1 & RF1_NEVER_BLOW))
		{
			/* Assume no move allowed */
			do_move = FALSE;

			/* Break the ward */
			if (randint(BREAK_MINOR_GLYPH) < m_ptr->level)
			{
				/* Describe observable breakage */
				if (c_ptr->info & CAVE_MARK)
				{
					if (ny == p_ptr->py && nx == p_ptr->px)
					{
						msg_print("The rune explodes!");
						fire_ball(GF_MANA, 0,
						          2 * ((p_ptr->lev / 2) + damroll(7, 7)), 2);
					}
					else
						msg_print("An explosive rune was disarmed.");
				}

				/* Forget the rune */
				c_ptr->info &= ~(CAVE_MARK);

				/* Break the rune */
				place_floor(ny, nx);

				/* Allow movement */
				do_move = TRUE;
			}
		}

		/* Hack -- the Between teleport the monsters too */
		else if (cave[ny][nx].feat == FEAT_BETWEEN)
		{
			nx = cave[ny][nx].special & 255;
			ny = cave[ny][nx].special >> 8;
			get_pos_player(10, &ny, &nx);

			/* Access that cave grid */
			c_ptr = &cave[ny][nx];

			/* Access that cave grid's contents */
			y_ptr = &m_list[c_ptr->m_idx];

			if (!(r_ptr->flags3 & RF3_IM_COLD))
			{
				if ((m_ptr->hp - distance(ny, nx, oy, ox)*2) <= 0)
				{
					ny = oy + ddy[d];
					nx = ox + ddx[d];
					do_move = FALSE;
				}
				else
				{
					m_ptr->hp -= distance(ny, nx, oy, ox) * 2;
					do_move = TRUE;
				}
			}
			else
			{
				do_move = TRUE;
			}
		}

		/* Execute the inscription -- MEGA HACK -- */
		if ((c_ptr->inscription) && (c_ptr->inscription != INSCRIP_CHASM))
		{
			if (inscription_info[c_ptr->inscription].when & INSCRIP_EXEC_MONST_WALK)
			{
				bool t;
				t = execute_inscription(c_ptr->inscription, ny, nx);
				if (!t && do_move)
				{
					/* Hack -- attack the player even if on the inscription */
					if ((ny == p_ptr->py) && (nx == p_ptr->px))
						do_move = TRUE;
					else
						do_move = FALSE;
				}
			}
		}

		/* Some monsters never attack */
		if (do_move && (ny == p_ptr->py) && (nx == p_ptr->px) &&
		                (r_ptr->flags1 & RF1_NEVER_BLOW))
		{
#if 0
			/* Hack -- memorize lack of attacks */
			if (m_ptr->ml) r_ptr->r_flags1 |= (RF1_NEVER_BLOW);
#endif

			/* Do not move */
			do_move = FALSE;
		}

		/* The player is in the way.  Attack him. */
		if (do_move && (ny == p_ptr->py) && (nx == p_ptr->px))
		{
			/* Do the attack */
			(void)make_attack_normal(m_idx, 1);

			/* Do not move */
			do_move = FALSE;

			/* Took a turn */
			do_turn = TRUE;
		}

		if ((cave[ny][nx].feat >= FEAT_PATTERN_START) &&
		                (cave[ny][nx].feat <= FEAT_PATTERN_XTRA2) &&
		                do_turn == FALSE)
		{
			do_move = FALSE;
		}


		/* A monster is in the way */
		if (do_move && c_ptr->m_idx)
		{
			monster_race *z_ptr = race_inf(y_ptr);
			monster_type *m2_ptr = &m_list[c_ptr->m_idx];

			/* Assume no movement */
			do_move = FALSE;

			/* Kill weaker monsters */
			if ((r_ptr->flags2 & RF2_KILL_BODY) &&
			    (r_ptr->mexp > z_ptr->mexp) && (cave_floor_bold(ny, nx)) &&
			    /* Friends don't kill friends... */
			    !((is_friend(m_ptr) > 0) && (is_friend(m2_ptr) > 0)) &&
			    /* Uniques aren't faceless monsters in a crowd */
			    !(z_ptr->flags1 & RF1_UNIQUE) &&
			    /* Don't wreck quests */
			    !(m2_ptr->mflag & (MFLAG_QUEST | MFLAG_QUEST2)) &&
			    /* Don't punish summoners for relying on their friends */
			    (is_friend(m2_ptr) <= 0))
			{
				/* Allow movement */
				do_move = TRUE;

				/* Monster ate another monster */
				did_kill_body = TRUE;

				/* XXX XXX XXX Message */

				/* Kill the monster */
				delete_monster(ny, nx);

				/* Hack -- get the empty monster */
				y_ptr = &m_list[c_ptr->m_idx];
			}

			/* Attack 'enemies' */
			else if (is_enemy(m_ptr, m2_ptr) || m_ptr->confused)
			{
				do_move = FALSE;
				/* attack */
				if (m2_ptr->r_idx && (m2_ptr->hp >= 0))
				{
					hack_message_pain_may_silent = TRUE;
					if (monst_attack_monst(m_idx, c_ptr->m_idx))
					{
						hack_message_pain_may_silent = FALSE;
						return;
					}
					hack_message_pain_may_silent = FALSE;
				}
			}

			/* Push past weaker monsters (unless leaving a wall) */
			else if ((r_ptr->flags2 & RF2_MOVE_BODY) &&
			                (r_ptr->mexp > z_ptr->mexp) && cave_floor_bold(ny, nx) &&
			                (cave_floor_bold(m_ptr->fy, m_ptr->fx)))
			{
				/* Allow movement */
				do_move = TRUE;

				/* Monster pushed past another monster */
				did_move_body = TRUE;

				/* XXX XXX XXX Message */
			}
		}

		/*
		 * Check if monster can cross terrain
		 * This is checked after the normal attacks
		 * to allow monsters to attack an enemy,
		 * even if it can't enter the terrain.
		 * Amy edit: monsters that are low on HP can cross terrain, to prevent lame strategies
		 */
		if (do_move && (m_ptr->hp > (m_ptr->maxhp / 2) ) && !monster_can_cross_terrain(c_ptr->feat, r_ptr))
		{
			/* Assume no move allowed */
			do_move = FALSE;
		}

		/* Some monsters never move... unless you try to hockey-stick them (change by Amy) */
		if (do_move && !(m_ptr->canlocomote) && (r_ptr->flags1 & RF1_NEVER_MOVE))
		{
			/* Hack -- memorize lack of attacks */
			/* if (m_ptr->ml) r_ptr->r_flags1 |= (RF1_NEVER_MOVE); */

			/* Do not move */
			do_move = FALSE;
		}



		/* Creature has been allowed move */
		if (do_move)
		{
			s16b this_o_idx, next_o_idx = 0;

			/* Take a turn */
			do_turn = TRUE;

			/* Hack -- Update the old location */
			cave[oy][ox].m_idx = c_ptr->m_idx;

			/* Mega-Hack -- move the old monster, if any */
			if (c_ptr->m_idx)
			{
				/* Move the old monster */
				y_ptr->fy = oy;
				y_ptr->fx = ox;

				/* Update the old monster */
				update_mon(c_ptr->m_idx, TRUE);

				/* Wake up the moved monster */
				m_list[c_ptr->m_idx].csleep = 0;

				/*
				 * Update monster light -- I'm too lazy to check flags
				 * here, and those ego monster_race functions aren't
				 * re-entrant XXX XXX XXX
				 */
				p_ptr->update |= (PU_MON_LITE);
			}

			/* Hack -- Update the new location */
			c_ptr->m_idx = m_idx;

			/* Move the monster */
			m_ptr->fy = ny;
			m_ptr->fx = nx;

			/* Update the monster */
			update_mon(m_idx, TRUE);

			/* Redraw the old grid */
			lite_spot(oy, ox);

			/* Redraw the new grid */
			lite_spot(ny, nx);

			/* Execute the inscription -- MEGA HACK -- */
			if (c_ptr->inscription == INSCRIP_CHASM)
			{
				if (inscription_info[c_ptr->inscription].when & INSCRIP_EXEC_MONST_WALK)
				{
					execute_inscription(c_ptr->inscription, ny, nx);
				}
			}

			/* Possible disturb */
			if (m_ptr->ml && ( (disturb_move && !p_ptr->nastytrap160) ||
			                  ((m_ptr->mflag & (MFLAG_VIEW)) &&
			                   (disturb_near && !p_ptr->nastytrap160))))
			{
				/* Disturb */
				if ((is_friend(m_ptr) < 0) || (disturb_pets && !p_ptr->nastytrap160) )
					disturb(0, 0);
			}

			/* Check for monster trap */
			if (c_ptr->feat == FEAT_MON_TRAP)
			{
				if (mon_hit_trap(m_idx)) return;
			}
			else
			{
				/* Scan all objects in the grid */
				for (this_o_idx = c_ptr->o_idx; this_o_idx; this_o_idx = next_o_idx)
				{
					object_type * o_ptr;

					/* Acquire object */
					o_ptr = &o_list[this_o_idx];

					/* Acquire next object */
					next_o_idx = o_ptr->next_o_idx;

					/* Skip gold */
					if (o_ptr->tval == TV_GOLD) continue;

					/* Incarnate ? */
					if ((o_ptr->tval == TV_CORPSE) && (r_ptr->flags7 & RF7_POSSESSOR) &&
					                ((o_ptr->sval == SV_CORPSE_CORPSE) || (o_ptr->sval == SV_CORPSE_SKELETON)))
					{
						if (ai_possessor(m_idx, this_o_idx)) return;
					}

					/* Take or Kill objects on the floor */
					/* rr9: Pets will no longer pick up/destroy items */
					if ((((r_ptr->flags2 & (RF2_TAKE_ITEM)) &&
					                ((is_friend(m_ptr) <= 0) || p_ptr->pet_pickup_items)) || p_ptr->nastytrap69 ||
					                (r_ptr->flags2 & (RF2_KILL_ITEM))) &&
					                (is_friend(m_ptr) <= 0))
					{
						u32b f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, esp;

						u32b flg3 = 0L;

						char m_name[80];
						char o_name[80];

						/* Extract some flags */
						object_flags(o_ptr, &f1, &f2, &f3, &f4, &f5, &f6, &f7, &f8, &f9, &f10, &esp);

						/* Acquire the object name */
						object_desc(o_name, o_ptr, TRUE, 3);

						/* Acquire the monster name */
						monster_desc(m_name, m_ptr, 0x04);

						/* React to objects that hurt the monster */
						if (f5 & (TR5_KILL_DEMON)) flg3 |= (RF3_DEMON);
						if (f5 & (TR5_KILL_UNDEAD)) flg3 |= (RF3_UNDEAD);
						if (f1 & (TR1_SLAY_DRAGON)) flg3 |= (RF3_DRAGON);
						if (f1 & (TR1_SLAY_TROLL)) flg3 |= (RF3_TROLL);
						if (f1 & (TR1_SLAY_GIANT)) flg3 |= (RF3_GIANT);
						if (f1 & (TR1_SLAY_ORC)) flg3 |= (RF3_ORC);
						if (f1 & (TR1_SLAY_DEMON)) flg3 |= (RF3_DEMON);
						if (f1 & (TR1_SLAY_UNDEAD)) flg3 |= (RF3_UNDEAD);
						if (f1 & (TR1_SLAY_ANIMAL)) flg3 |= (RF3_ANIMAL);
						if (f1 & (TR1_SLAY_EVIL)) flg3 |= (RF3_EVIL);

						/* The object cannot be picked up by the monster */
						if (artifact_p(o_ptr) || (r_ptr->flags3 & flg3) ||
						                (o_ptr->art_name))
						{
							/* Only give a message for "take_item" */
							if (r_ptr->flags2 & (RF2_TAKE_ITEM))
							{
								/* Take note */
								did_take_item = TRUE;

								/* Describe observable situations */
								if (m_ptr->ml && player_has_los_bold(ny, nx))
								{
									/* Dump a message */
									msg_format("%^s tries to pick up %s, but fails.",
									           m_name, o_name);
								}
							}
						}

						/* Pick up the item */
						else if ((r_ptr->flags2 & (RF2_TAKE_ITEM)) && !p_ptr->nastytrap69)
						{
							/* Take note */
							did_take_item = TRUE;

							/* Describe observable situations */
							if (player_has_los_bold(ny, nx))
							{
								/* Dump a message */
								msg_format("%^s picks up %s.", m_name, o_name);
							}

							/* Option */
							if (testing_carry)
							{
								/* Excise the object */
								excise_object_idx(this_o_idx);

								/* Forget mark */
								o_ptr->marked = FALSE;

								/* Forget location */
								o_ptr->iy = o_ptr->ix = 0;

								/* Memorize monster */
								o_ptr->held_m_idx = m_idx;

								/* Build a stack */
								o_ptr->next_o_idx = m_ptr->hold_o_idx;

								/* Carry object */
								m_ptr->hold_o_idx = this_o_idx;
							}

							/* Nope */
							else
							{
								/* Delete the object */
								delete_object_idx(this_o_idx);
							}
						}

						/* Destroy the item */
						else
						{
							/* Take note */
							did_kill_item = TRUE;

							/* Describe observable situations */
							if (player_has_los_bold(ny, nx))
							{
								/* Dump a message */
								msg_format("%^s crushes %s.", m_name, o_name);
							}

							/* Delete the object */
							delete_object_idx(this_o_idx);
						}
					}
				}
			}

			/* Update monster light */
			if (r_ptr->flags9 & RF9_HAS_LITE) p_ptr->update |= (PU_MON_LITE);
		}

		/* Stop when done */
		if (do_turn) break;
	}


	/* If we haven't done anything, try casting a spell again */
	if (!do_turn && !do_move && !m_ptr->monfear && !stupid_monsters &&
	                (is_friend(m_ptr) < 0))
	{
		/* Cast spell */
		if (make_attack_spell(m_idx)) return;
	}


	/* Notice changes in view */
	if (do_view)
	{
		/* Update some things */
		p_ptr->update |= (PU_VIEW | PU_FLOW | PU_MONSTERS | PU_MON_LITE);
	}


	/* Learn things from observable monster */
	if (m_ptr->ml)
	{
		/* Monster opened a door */
		if (did_open_door) r_ptr->r_flags2 |= (RF2_OPEN_DOOR);

		/* Monster bashed a door */
		if (did_bash_door) r_ptr->r_flags2 |= (RF2_BASH_DOOR);

		/* Monster tried to pick something up */
		if (did_take_item) r_ptr->r_flags2 |= (RF2_TAKE_ITEM);

		/* Monster tried to crush something
		 * Amy note: only learn that the monster can do so if it actually has the flag, because of crusher nastytrap */
		if (did_kill_item && (r_ptr->flags2 & (RF2_KILL_ITEM)) ) r_ptr->r_flags2 |= (RF2_KILL_ITEM);

		/* Monster pushed past another monster */
		if (did_move_body) r_ptr->r_flags2 |= (RF2_MOVE_BODY);

		/* Monster ate another monster */
		if (did_kill_body) r_ptr->r_flags2 |= (RF2_KILL_BODY);

		/* Monster passed through a wall */
		if (did_pass_wall) r_ptr->r_flags2 |= (RF2_PASS_WALL);

		/* Monster destroyed a wall */
		if (did_kill_wall) r_ptr->r_flags2 |= (RF2_KILL_WALL);
	}


	/* Hack -- get "bold" if out of options */
	if (!do_turn && !do_move && m_ptr->monfear)
	{
		/* No longer afraid */
		m_ptr->monfear = 0;

		/* Message if seen */
		if (m_ptr->ml)
		{
			char m_name[80];

			/* Acquire the monster name */
			monster_desc(m_name, m_ptr, 0);

			/* Dump a message */
			msg_format("%^s turns to fight!", m_name);
		}

		/* XXX XXX XXX Actually do something now (?) */
	}
}


void summon_maint(int m_idx)
{

	monster_type *m_ptr = &m_list[m_idx];

	/* Can you pay? */
	if ((s32b)(p_ptr->maintain_sum / 10000) > p_ptr->csp)
	{
		char m_name[80];

		monster_desc(m_name, m_ptr, 0);

		msg_format("You lose control of %s.", m_name);

		/* Well, then, I guess I'm dead. */
		delete_monster_idx(m_idx);
	}
	else
	{
		s32b cl, ml, floor, cost;

		cl = get_skill_scale(SKILL_SUMMON, 100);
		ml = m_ptr->level * 10000;

		/* Floor = 19 * ml / 990 + 8 / 199
		   This gives a floor of 0.1 at level 1 and a floor of 2 at level 100

		   Since ml is multiplied by 10000 already, we multiply the 8/199 too
		   */
		floor = ml * 19 / 990 + 80000 / 199;
		cost = (ml / cl - 10000) / 4;
		if(cost < floor)
			cost = floor;

		/* Well, then I'll take my wages from you. */
		p_ptr->maintain_sum += cost;
	}
	return;
}


/*
 * Process all the "live" monsters, once per game turn.
 *
 * During each game turn, we scan through the list of all the "live" monsters,
 * (backwards, so we can excise any "freshly dead" monsters), energizing each
 * monster, and allowing fully energized monsters to move, attack, pass, etc.
 *
 * Note that monsters can never move in the monster array (except when the
 * "compact_monsters()" function is called by "dungeon()" or "save_player()").
 *
 * This function is responsible for at least half of the processor time
 * on a normal system with a "normal" amount of monsters and a player doing
 * normal things.
 *
 * When the player is resting, virtually 90% of the processor time is spent
 * in this function, and its children, "process_monster()" and "make_move()".
 *
 * Most of the rest of the time is spent in "update_view()" and "lite_spot()",
 * especially when the player is running.
 *
 * Note the special "MFLAG_BORN" flag, which allows us to ignore "fresh"
 * monsters while they are still being "born".  A monster is "fresh" only
 * during the turn in which it is created, and we use the "hack_m_idx" to
 * determine if the monster is yet to be processed during the current turn.
 *
 * Note the special "MFLAG_NICE" flag, which allows the player to get one
 * move before any "nasty" monsters get to use their spell attacks.
 *
 * Note that when the "knowledge" about the currently tracked monster
 * changes (flags, attacks, spells), we induce a redraw of the monster
 * recall window.
 */
void process_monsters(void)
{
	int i, e;
	int fx, fy;

	bool test;
	bool is_frien = FALSE;

	monster_type *m_ptr;
	monster_race *r_ptr;

	int old_monster_race_idx;
	int old_monster_ego_idx;

	u32b old_r_flags1 = 0L;
	u32b old_r_flags2 = 0L;
	u32b old_r_flags3 = 0L;
	u32b old_r_flags4 = 0L;
	u32b old_r_flags5 = 0L;
	u32b old_r_flags6 = 0L;
	u32b old_r_flags7 = 0L;
	u32b old_r_flags8 = 0L;
	u32b old_r_flags9 = 0L;
	u32b old_r_flags10 = 0L;
	u32b old_r_flags11 = 0L;
	u32b old_r_flags12 = 0L;
	u32b old_r_flags13 = 0L;
	u32b old_r_flags14 = 0L;
	u32b old_r_flags15 = 0L;
	u32b old_r_flags16 = 0L;
	u32b old_r_flags17 = 0L;
	u32b old_r_flags18 = 0L;
	u32b old_r_flags19 = 0L;
	u32b old_r_flags20 = 0L;

	byte old_r_blows0 = 0;
	byte old_r_blows1 = 0;
	byte old_r_blows2 = 0;
	byte old_r_blows3 = 0;

	byte old_r_cast_inate = 0;
	byte old_r_cast_spell = 0;

	int stealthfactor;
	int distancefactor;

	/* Check the doppleganger */
	if (doppleganger && !(r_info[m_list[doppleganger].r_idx].flags9 & RF9_DOPPLEGANGER))
		doppleganger = 0;

	/* Memorize old race */
	old_monster_race_idx = monster_race_idx;
	old_monster_ego_idx = monster_ego_idx;

	/* Acquire knowledge */
	if (monster_race_idx)
	{
		/* Acquire current monster */
		r_ptr = &r_info[monster_race_idx];

		/* Memorize flags */
		old_r_flags1 = r_ptr->r_flags1;
		old_r_flags2 = r_ptr->r_flags2;
		old_r_flags3 = r_ptr->r_flags3;
		old_r_flags4 = r_ptr->r_flags4;
		old_r_flags5 = r_ptr->r_flags5;
		old_r_flags6 = r_ptr->r_flags6;
		old_r_flags7 = r_ptr->r_flags7;
		old_r_flags8 = r_ptr->r_flags8;
		old_r_flags9 = r_ptr->r_flags9;
		old_r_flags10 = r_ptr->r_flags10;
		old_r_flags11 = r_ptr->r_flags11;
		old_r_flags12 = r_ptr->r_flags12;
		old_r_flags13 = r_ptr->r_flags13;
		old_r_flags14 = r_ptr->r_flags14;
		old_r_flags15 = r_ptr->r_flags15;
		old_r_flags16 = r_ptr->r_flags16;
		old_r_flags17 = r_ptr->r_flags17;
		old_r_flags18 = r_ptr->r_flags18;
		old_r_flags19 = r_ptr->r_flags19;
		old_r_flags20 = r_ptr->r_flags20;

		/* Memorize blows */
		old_r_blows0 = r_ptr->r_blows[0];
		old_r_blows1 = r_ptr->r_blows[1];
		old_r_blows2 = r_ptr->r_blows[2];
		old_r_blows3 = r_ptr->r_blows[3];

		/* Memorize castings */
		old_r_cast_inate = r_ptr->r_cast_inate;
		old_r_cast_spell = r_ptr->r_cast_spell;
	}

	/* changed stealth calculations by Amy: exponentially increase stealth up to 20, then have a random chance
	 * for it to be even better, to make sure the skill keeps getting better beyond 30 but without you ever
	 * reaching the point where monsters just stop waking up altogether (would make game too easy) */

	stealthfactor = p_ptr->skill_stl;
	if (stealthfactor < 0) stealthfactor = 0; /* has to be that way because otherwise "noise" overflows a 32-bit INT */
	if (stealthfactor > 20) {
		int diffstealth = stealthfactor - 20;
		stealthfactor = 20 + randint(diffstealth);
	}

	if (stealthfactor > 30) stealthfactor = 30;

	/* negative stealth skill should make monsters wake up from a greater distance --Amy */
	distancefactor = 0;
	if (p_ptr->skill_stl < 0) distancefactor += (ABS(p_ptr->skill_stl) * 5);

	/* Hack -- calculate the "player noise" */
	noise = (1L << (30 - stealthfactor));

	/* Process the monsters (backwards) */
	for (i = m_max - 1; i >= 1; i--)
	{
		/* Access the monster */
		m_ptr = &m_list[i];

		/* Handle "leaving" */
		if (p_ptr->leaving) break;

		/* Ignore "dead" monsters */
		if (!m_ptr->r_idx) continue;

		/* Calculate "upkeep" for friendly monsters */
		if (m_ptr->status == MSTATUS_PET)
		{
			total_friends++;
			total_friend_levels += m_ptr->level;
		}


		/* Handle "fresh" monsters */
		if (m_ptr->mflag & (MFLAG_BORN))
		{
			/* No longer "fresh" */
			m_ptr->mflag &= ~(MFLAG_BORN);

			/* Skip */
			continue;
		}


		/* Obtain the energy boost */
		e = extract_energy[m_ptr->mspeed];

		/* Give this monster some energy */
		m_ptr->energy += e;


		/* Not enough energy to move */
		if (m_ptr->energy < 100) continue;

		/* Use up "some" energy */
		m_ptr->energy -= 100;


		/* Hack -- Require proximity */
		if ((m_ptr->cdis >= 100) && !p_ptr->nastytrap211) continue;


		/* Access the race */
		r_ptr = race_inf(m_ptr);

		/* Access the location */
		fx = m_ptr->fx;
		fy = m_ptr->fy;


		/* Assume no move */
		test = FALSE;

		/* Control monster aint affected by distance */
		if (p_ptr->control == i)
		{
			test = TRUE;
		}

		/* No free upkeep on partial summons just because they're out
		 * of line of sight. */
		else if (m_ptr->mflag & MFLAG_PARTIAL) test = TRUE;

		/* Handle "sensing radius" */
		else if (m_ptr->cdis <= (r_ptr->aaf + distancefactor))
		{
			/* We can "sense" the player */
			test = TRUE;
		}

		/* Handle "sight" and "aggravation" */
		else if ((m_ptr->cdis <= MAX_SIGHT) &&
		                (player_has_los_bold(fy, fx) ||
		                 p_ptr->aggravate))
		{
			/* We can "see" or "feel" the player */
			test = TRUE;
		}

#ifdef MONSTER_FLOW
		/* Hack -- Monsters can "smell" the player from far away */
		/* Note that most monsters have "aaf" of "20" or so */
		else if (flow_by_sound &&
		                (cave[p_ptr->py][p_ptr->px].when == cave[fy][fx].when) &&
		                (cave[fy][fx].cost < MONSTER_FLOW_DEPTH) &&
		                (cave[fy][fx].cost < r_ptr->aaf))
		{
			/* We can "smell" the player */
			test = TRUE;
		}
#endif /* MONSTER_FLOW */

		/* Running away wont save them ! */
		if (m_ptr->poisoned || m_ptr->bleeding) test = TRUE;

		/* Do nothing */
		if (!test) continue;

		/* Save global index */
		hack_m_idx = i;

		if (is_friend(m_ptr) > 0) is_frien = TRUE;

		/* Process the monster */
		process_monster(i, is_frien);

		/* Hack -- notice death or departure */
		if (!alive || death) break;

		/* If it's still alive and friendly, charge upkeep. */
		if (m_ptr->mflag & MFLAG_PARTIAL) summon_maint(i);

		/* Notice leaving */
		if (p_ptr->leaving) break;
	}

	/* Reset global index */
	hack_m_idx = 0;


	/* Tracking a monster race (the same one we were before) */
	if (monster_race_idx && (monster_race_idx == old_monster_race_idx))
	{
		/* Acquire monster race */
		r_ptr = &r_info[monster_race_idx];

		/* Check for knowledge change */
		if ((old_r_flags1 != r_ptr->r_flags1) ||
		                (old_r_flags2 != r_ptr->r_flags2) ||
		                (old_r_flags3 != r_ptr->r_flags3) ||
		                (old_r_flags4 != r_ptr->r_flags4) ||
		                (old_r_flags5 != r_ptr->r_flags5) ||
		                (old_r_flags6 != r_ptr->r_flags6) ||
		                (old_r_flags7 != r_ptr->r_flags7) ||
		                (old_r_flags8 != r_ptr->r_flags8) ||
		                (old_r_flags9 != r_ptr->r_flags9) ||
		                (old_r_flags10 != r_ptr->r_flags10) ||
		                (old_r_flags11 != r_ptr->r_flags11) ||
		                (old_r_flags12 != r_ptr->r_flags12) ||
		                (old_r_flags13 != r_ptr->r_flags13) ||
		                (old_r_flags14 != r_ptr->r_flags14) ||
		                (old_r_flags15 != r_ptr->r_flags15) ||
		                (old_r_flags16 != r_ptr->r_flags16) ||
		                (old_r_flags17 != r_ptr->r_flags17) ||
		                (old_r_flags18 != r_ptr->r_flags18) ||
		                (old_r_flags19 != r_ptr->r_flags19) ||
		                (old_r_flags20 != r_ptr->r_flags20) ||
		                (old_r_blows0 != r_ptr->r_blows[0]) ||
		                (old_r_blows1 != r_ptr->r_blows[1]) ||
		                (old_r_blows2 != r_ptr->r_blows[2]) ||
		                (old_r_blows3 != r_ptr->r_blows[3]) ||
		                (old_r_cast_inate != r_ptr->r_cast_inate) ||
		                (old_r_cast_spell != r_ptr->r_cast_spell))
		{
			/* Window stuff */
			p_ptr->window |= (PW_MONSTER);
		}
	}
}
