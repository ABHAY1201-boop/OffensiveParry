# ⚔️ OffensiveParry

### A Third-Person Boss Combat Prototype | Unreal Engine 5.9 | C++

**OffensiveParry** is a third-person action-combat prototype built with Unreal Engine 5.9, focused on an offensive parrying system, challenging boss encounters, animation-driven combat, and cinematic combat interactions.

The project explores a combat design where parrying is not simply a defensive reaction. It is an active combat mechanic that allows the player to interrupt enemy attacks, create openings, build pressure, and turn enemy aggression against them.

---

## 🎮 Core Features

### ⚔️ 1. Offensive Parry Combat
- Animation-driven attack and parry windows.
- Offensive parry interactions during enemy attacks.
- Attack hit detection and combat resolution.
- Combat state management.
- Hit reactions and stagger interactions.
- Counter Break mechanic with cooldown management.

### 🩸 2. Advanced Boss Combat
- Dedicated enemy boss combat component.
- Multiple attack selections based on player distance.
- Phase-based boss combat.
- Blocking and defensive reactions.
- Posture damage and posture-break mechanics.
- Front and rear takedowns.
- Stealth attacks.
- Final stun and deathblow sequence.

### 🤖 3. Custom Boss AI
- AI Perception-based player detection.
- Roaming and patrol behaviour.
- Dynamic chasing and movement-speed adjustment.
- Combat engagement and attack selection.
- Strafing and repositioning.
- Target awareness and disengagement behaviour.
- Special behaviour during cinematic sequences and stagger states.

### 🎬 4. Cinematic Clash System
- Paired player and boss animation montages.
- Fighter alignment and synchronized interactions.
- Cinematic camera control.
- Multiple camera shots and transitions.
- Hit-stop and slow-motion effects.
- Temporary input and AI movement restrictions.

### 🔒 5. Lock-On System
- Enemy target acquisition.
- Target switching.
- Lock-on camera tracking.
- Character facing and rotation control.
- Target-loss and lock-on break handling.

### 🔥 6. Ember Ward — Boss Arena System
A dedicated arena containment system that manages the boss encounter.

- Arena barrier activation when the player enters the fight area.
- Rising and sealing animation states.
- Player and boss containment.
- Ember ripple feedback when touching the arena boundary.
- Arena release after the boss encounter.

### ❤️ 7. Health and Damage Systems
- Dedicated health components.
- Damage handling and death management.
- Lethal damage interception for the boss's final stun sequence.
- Player defeat and level reload handling.
- Boss victory handling.

### 🖥️ 8. Steel Ember HUD
A custom combat HUD system featuring:

- Player health display.
- Boss health display.
- Boss name and phase presentation.
- Boss posture indicator.
- Lock-on marker.
- Final stun marker.
- Combat prompts and contextual feedback.
- Cinematic letterbox transitions.
- Combat event-driven UI updates.

### ✨ 9. Combat Visual and Audio Effects
- Dedicated combat FX component.
- Niagara visual effects.
- Audio feedback.
- Weapon and character trail effects.
- Decal effects.
- Footstep audio handling.
- Data-driven combat FX profiles.

---

## 🏗️ Technical Architecture

The project uses a modular C++ component-based architecture.

| Class / Component | Responsibility |
|---|---|
| `APlayerCharacter` | Player character, camera and input handling |
| `UPlayerCombatComponent` | Player attacks, offensive parry, counter break and takedowns |
| `AEnemyBoss` | Boss identity, movement configuration and phase management |
| `AEnemyAIController` | Boss perception, roaming, chasing and combat behaviour |
| `UEnemyCombatComponent` | Boss attacks, blocking, posture and defeat mechanics |
| `UCombatComponent` | Shared combat foundation and combat-state management |
| `UHealthComponent` | Health, damage and death handling |
| `ULockOnComponent` | Player lock-on and target tracking |
| `ULockOnTargetComponent` | Lock-on target identification |
| `UCinematicClashComponent` | Paired cinematic clash sequences |
| `AEmberWard` | Boss arena activation and containment |
| `USteelEmberHUDWidget` | Combat HUD and visual feedback |
| `UCombatFXComponent` | Combat visual and audio effects |
| `UCombatFXProfile` | Data-driven combat FX configuration |

### Animation Integration

Combat interactions are connected to animation through custom Animation Notifies and Notify States.

- `UAnimNotifyState_AttackWindow`
- `UAnimNotifyState_ParryWindow`
- `UAnimNotify_CombatFX`

These allow combat windows and effect triggers to be synchronized with animation playback.

---

## 🛠️ Technology Stack

- **Game Engine:** Unreal Engine 5.9
- **Programming Language:** C++
- **Visual Scripting:** Unreal Engine Blueprints
- **Input:** Enhanced Input
- **AI:** AI Controller and AI Perception
- **Animation:** Animation Montages and Animation Notifies
- **VFX:** Niagara
- **UI:** UMG
- **IDE:** Visual Studio 2022
- **Version Control:** Git and GitHub

---

## 📂 Project Structure

```text
OffensiveParry/
│
├── Config/
│
├── Content/
│   ├── Characters/
│   ├── Animations/
│   ├── Blueprints/
│   ├── UI/
│   ├── VFX/
│   └── Audio/
│
├── Source/
│   └── OffensiveParry/
│       ├── Characters/
│       ├── Combat/
│       ├── AI/
│       ├── Components/
│       ├── Animation/
│       ├── UI/
│       └── OffensiveParry.Build.cs
│
├── OffensiveParry.uproject
└── README.md
```

*The directory tree above illustrates the project's main organization; exact subfolder names may differ.*

---

## 🚀 Project Setup

1. Clone or download this repository.
2. Locate `OffensiveParry.uproject`.
3. Open the project using Unreal Engine 5.9.
4. Allow Unreal Engine to compile the C++ modules if required.
5. Open the project and configure any required assets or input settings.
6. Launch the configured gameplay level.

**Note:** The repository's project assets and configuration determine the exact setup requirements. External assets or plugins, if used, may need to be installed separately.

---

## 🎯 Project Objective

The objective of OffensiveParry was to explore and implement a more involved third-person combat experience through C++ gameplay programming.

The project combines offensive parrying, animation-driven combat, custom boss AI, posture-based encounters, cinematic interactions, and modular gameplay systems into one combat prototype.

---

## 📌 Development Status

**Project Status:** Completed Portfolio Project

OffensiveParry represents the more refined implementation of the offensive-parry combat concept explored in my earlier RhythmParry project.

This project focuses on developing and integrating the combat mechanics, boss encounter systems, AI behaviour, and supporting gameplay architecture into a more complete experience.
