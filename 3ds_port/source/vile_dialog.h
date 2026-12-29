#pragma once
// Intro_Level conversations. speaker 0 = Vile, 1 = X.
#include "dialog.h"
using VileLine = DialogLine;
static constexpr VileLine VILE_DIALOG_PRE[] =
{
	{ 0, LocKey::introVilePrefightVile1 },
	{ 0, LocKey::introVilePrefightVile2 },
	{ 1, LocKey::introVilePrefightX1 },
	{ 0, LocKey::introVilePrefightVile3 },
	{ 1, LocKey::introVilePrefightX2 },
	{ 0, LocKey::introVilePrefightVile4 },
};
static constexpr VileLine VILE_DIALOG_X_WINS[] =
{
	{ 0, LocKey::introVilePostfightVile1xWins },
	{ 1, LocKey::introVilePostfightX1xWins },
	{ 0, LocKey::introVilePostfightVile2 },
	{ 0, LocKey::introVilePostfightVile3 },
	{ 0, LocKey::introVilePostfightVile4 },
	{ 1, LocKey::introVilePostfightX2 },
	{ 0, LocKey::introVilePostfightVile5 },
	{ 0, LocKey::introVilePostfightVile6 },
};
static constexpr VileLine VILE_DIALOG_VILE_WINS[] =
{
	{ 0, LocKey::introVilePostfightVile1 },
	{ 1, LocKey::introVilePostfightX1 },
	{ 0, LocKey::introVilePostfightVile2 },
	{ 0, LocKey::introVilePostfightVile3 },
	{ 0, LocKey::introVilePostfightVile4 },
	{ 1, LocKey::introVilePostfightX2 },
	{ 0, LocKey::introVilePostfightVile5 },
	{ 0, LocKey::introVilePostfightVile6 },
};
// Zero's closing talk (intro_end.tres): speaker 2 = Zero, 3 = X with closed eyes.
static constexpr VileLine VILE_DIALOG_OUTRO[] =
{
	{ 2, LocKey::introEndZero1 },
	{ 3, LocKey::introEndX1 },
	{ 2, LocKey::introEndZero2 },
	{ 2, LocKey::introEndZero3 },
	{ 2, LocKey::introEndZero4 },
	{ 2, LocKey::introEndZero5 },
	{ 2, LocKey::introEndZero6 },
	{ 3, LocKey::introEndX2 },
	{ 2, LocKey::introEndZero7 },
	{ 3, LocKey::introEndX3 },
	{ 3, LocKey::introEndX4 },
	{ 3, LocKey::introEndX5 },
	{ 2, LocKey::introEndZero8 },
	{ 2, LocKey::introEndZero9 },
};
