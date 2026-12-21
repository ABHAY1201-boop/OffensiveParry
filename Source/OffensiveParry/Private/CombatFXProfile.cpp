// Fill out your copyright notice in the Description page of Project Settings.

#include "CombatFXProfile.h"

const FCombatLimbFX* UCombatFXProfile::FindLimb(FName SocketName) const
{
	const FCombatLimbFX* Fallback = nullptr;

	for (const FCombatLimbFX& Limb : Limbs)
	{
		if (Limb.Socket != NAME_None)
		{
			if (Limb.Socket == SocketName)
			{
				return &Limb;
			}
		}
		else if (!Fallback)
		{
			Fallback = &Limb;
		}
	}

	return Fallback;
}
