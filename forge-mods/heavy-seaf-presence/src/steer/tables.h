/* SEAF steering data for game build 25480438: entity type hashes (the u64 at the start of an entity row) and what the
 * steering rules need to know about each. The numbers are game facts; the selection follows Smarter SEAF 1.1.0
 * (chef.smarter-seaf, HellForge portal 144), whose behaviour this module re-implements. Transcribed by script
 * from that mod's data file and checked in; armor_table is sorted for a binary search.
 *
 * armor_table is the one list of armored enemies: it also carries the 20 heavies that only the Tank Hunter list knew
 * (armor 4 and up, from the armor table of the Smarter Guard Dogs & Sentries mod for this build), so what a specialist
 * spends the EAT on, what a rifleman leaves alone and what a Tank Hunter goes for first cannot disagree. */
#pragma once
#include <stdint.h>
namespace steer {
struct Armor { uint64_t type; uint8_t av, legs, skip, no_eat; };
/* av: armor value. legs: a weaker part a soldier with that penetration can still hurt (0: none). skip: nobody shoots it
 * (dropships, ships). no_eat: never worth a specialist's single EAT. Sorted by type. Armor 4 and up is what specialists
 * and Tank Hunter squads go for first. */
inline constexpr Armor armor_table[] = {
    {0x00bcf8247a544cdcull, 5, 0, 0, 0}, /* Tank hull */
    {0x019610dfe2e4ab79ull, 5, 0, 0, 1}, /* Hive Lord (shard f 02) */
    {0x01ecb61cfba04732ull, 2, 0, 0, 1}, /* Rocket Devastator (Iron Fleet) */
    {0x03ed7c9298237257ull, 2, 0, 0, 1}, /* Devastator (heavy weapon) (Incineration Corps) */
    {0x070bc8d3e18bb8f9ull, 2, 0, 0, 1}, /* Devastator (cannon) */
    {0x097150e4fba7baafull, 4, 0, 0, 0}, /* Spore Charger (tier1) */
    {0x09cd7fc0ba3ffcf4ull, 6, 0, 0, 1}, /* Hive Lord (r mandible) */
    {0x0a2bbb5dd1dc065full, 5, 0, 0, 1}, /* Hive Lord (r leg) */
    {0x0ab7b92b131c228cull, 4, 0, 0, 0}, /* Rupture Charger */
    {0x0acde1a3ae2eb027ull, 2, 0, 0, 1}, /* Devastator (shotgun) (Jet Brigade) */
    {0x0bd274fdd3b20e90ull, 10, 0, 1, 0}, /* Illuminate Overship */
    {0x0c95f5e9fbda85a5ull, 2, 0, 0, 1}, /* Rocket Devastator (Ivory Legion) */
    {0x0de06d0359ce6b1cull, 5, 0, 0, 0}, /* Tank (mortar) */
    {0x137988cea16458f7ull, 4, 0, 0, 0}, /* Hulk Bruiser */
    {0x150ffdb619e0060dull, 5, 0, 0, 1}, /* Hive Lord (tier3) */
    {0x16023e554fee830eull, 5, 0, 0, 0}, /* Tank hull machine gun */
    {0x1614f01ade1aac64ull, 5, 0, 0, 1}, /* Hive Lord (shard b 03) */
    {0x184ad328cc8c6010ull, 4, 0, 0, 0}, /* Impaler (predator) */
    {0x1897bdd32105d2dcull, 4, 0, 0, 0}, /* Hulk Scorcher */
    {0x18a07ac28c3b8258ull, 4, 0, 0, 0}, /* Rupture Charger (tier 2) */
    {0x19e18b46ec55d94aull, 3, 0, 0, 0}, /* Stingray */
    {0x1a7fcdff98c664b0ull, 4, 0, 0, 0}, /* Charger */
    {0x1cc0cbc3c8c203e6ull, 4, 0, 0, 0}, /* Charger (tier 2) */
    {0x1d7c1121d14d4640ull, 4, 0, 0, 0}, /* Charger (predator) */
    {0x1e66ee1f6f7fd00eull, 4, 0, 0, 0}, /* Hulk Obliterator */
    {0x1e6a385598cba826ull, 4, 0, 0, 0}, /* Rupture Charger (predator) */
    {0x2683800ebc99c5beull, 4, 0, 0, 0}, /* Impaler (tier3) */
    {0x282eb766c1ffa6a1ull, 3, 0, 0, 0}, /* Gunship */
    {0x2a346bf4552997e2ull, 4, 0, 0, 1}, /* Scout Strider (heavy machine gun) */
    {0x2c1a7790c435fd67ull, 2, 0, 0, 0}, /* Automaton MG Emplacement */
    {0x2cf3488c4845f8bdull, 5, 0, 0, 0}, /* Cannon Turret */
    {0x2ed3696e12a14d4cull, 4, 2, 0, 1}, /* Heavy Devastator (fusion repeater) */
    {0x2ee35a025f7be547ull, 4, 0, 0, 0}, /* Charger (tier 1) */
    {0x2f3ecea87263f777ull, 4, 0, 0, 0}, /* Dragonroach (tier2) */
    {0x3045ad506156c217ull, 2, 0, 0, 1}, /* Devastator (shotgun) (Iron Fleet) */
    {0x30f2dee2333f227aull, 4, 0, 0, 0}, /* Factory Strider */
    {0x31bae74d2f064d8dull, 5, 0, 0, 0}, /* Annihilator Tank */
    {0x32cdeada234fb8dfull, 4, 0, 0, 0}, /* Hulk Bruiser */
    {0x33b3e0ce8d179eecull, 2, 0, 0, 1}, /* Jet Brigade Devastator (jump pack) */
    {0x3552e6e38336b99dull, 4, 0, 0, 0}, /* Charger Behemoth (gloom) */
    {0x356de4a7808ef3e3ull, 5, 0, 0, 0}, /* Minigun (Factory Strider / Vox Engine) */
    {0x36390775d61159ebull, 5, 0, 0, 0}, /* Annihilator Tank */
    {0x387d5f34dee8ed58ull, 2, 0, 0, 1}, /* Devastator (Jet Brigade) */
    {0x390e6b3d2f26bd70ull, 4, 0, 0, 0}, /* War Strider (part) */
    {0x3aff5fd7d5450b99ull, 4, 0, 0, 0}, /* Charger Behemoth */
    {0x3d75b189bf969ec0ull, 5, 0, 0, 1}, /* Hive Lord (shard f 03) */
    {0x3d9c95bd03c0c7cfull, 4, 2, 0, 1}, /* Heavy Devastator */
    {0x3e0537d606438feaull, 4, 0, 0, 0}, /* Hulk Scorcher */
    {0x446825542ef85f41ull, 4, 0, 0, 0}, /* Impaler (tier 1) */
    {0x453fe22c634eb30full, 4, 0, 0, 0}, /* Gatekeeper */
    {0x48c91e42b9f16512ull, 4, 0, 0, 0}, /* Factory Strider (rotary cannon) */
    {0x49674794a165eda8ull, 5, 0, 0, 0}, /* Shredder Tank */
    {0x4d61156dd350a82bull, 4, 0, 0, 0}, /* Hulk (autocannon arm) */
    {0x4daec072f9395162ull, 2, 0, 0, 1}, /* Devastator (shotgun) (Incineration Corps) */
    {0x4e342031a9d5c4f9ull, 4, 0, 0, 1}, /* Leviathan (cannon turret) */
    {0x50d9042eea9da250ull, 4, 0, 0, 0}, /* Dragonroach (tier3) */
    {0x53d8919d7b8abd67ull, 5, 0, 0, 0}, /* Annihilator Tank */
    {0x555069735072f167ull, 5, 0, 0, 1}, /* Hive Lord (tier1) */
    {0x5581097fe8bad0cfull, 4, 0, 0, 0}, /* Hulk Scorcher (Iron Fleet) */
    {0x5618ff7dcba169deull, 4, 0, 0, 0}, /* Charger Behemoth (tier 2) */
    {0x56b7f620948be11eull, 4, 0, 0, 0}, /* Anti-Air Emplacement */
    {0x57eed0eac346cd9dull, 2, 0, 0, 1}, /* Devastator (Ivory Legion) */
    {0x58b2b86c11369241ull, 4, 2, 0, 1}, /* Heavy Devastator (Ivory Legion) */
    {0x5b89ba8c3a303363ull, 5, 0, 0, 1}, /* Hive Lord (tier 3) */
    {0x5d142c3a73ebc634ull, 5, 0, 0, 0}, /* Barrager Tank turret */
    {0x611ba777783b08a2ull, 5, 0, 0, 0}, /* Vox Engine turret */
    {0x6127e8bb9026de42ull, 4, 0, 0, 0}, /* Dragonroach (predator) */
    {0x6293d7ab6e681855ull, 4, 0, 0, 0}, /* Mortar Emplacement (gun) */
    {0x63df3d07b7424588ull, 5, 0, 0, 0}, /* Barrager Tank */
    {0x64d3a01db1863ccbull, 4, 0, 0, 0}, /* Hulk Scorcher (Jet Brigade) */
    {0x651f72844a012959ull, 2, 0, 0, 1}, /* Devastator (heavy weapon) (Jet Brigade) */
    {0x65a81640a158d4a0ull, 4, 0, 0, 0}, /* Impaler (gloom) */
    {0x6728b887e4a17d0dull, 4, 0, 0, 0}, /* Dragonroach (gloom) */
    {0x68d696b3ddc8efa0ull, 4, 0, 0, 0}, /* Hulk (Iron Fleet) */
    {0x6acb7837c592b516ull, 4, 0, 0, 0}, /* Spore Charger (tier3) */
    {0x6b202392f4ab605eull, 4, 0, 0, 0}, /* Spore Charger */
    {0x6bd57fd70a200f03ull, 4, 0, 0, 0}, /* Dragonroach (tier 1) */
    {0x6dab2eadf5d8b692ull, 4, 0, 0, 0}, /* Hulk Firebomber */
    {0x6dd3c4f82f64f81dull, 4, 0, 0, 0}, /* Spore Charger (tier 2) */
    {0x712123d7050156ceull, 4, 0, 0, 0}, /* Charger Behemoth (tier 3) */
    {0x725647c42e84de3dull, 4, 0, 0, 0}, /* Rupture Charger (gloom) */
    {0x74e2285c01da4f71ull, 5, 0, 1, 0}, /* Warp Ship */
    {0x793d676154cce8f9ull, 4, 2, 0, 1}, /* Heavy Devastator (Iron Fleet) */
    {0x7ab2961e1725be57ull, 5, 0, 0, 1}, /* Hive Lord (tier 2) */
    {0x7acb4bd753b71de0ull, 4, 0, 0, 1}, /* Leviathan (cannon turret) */
    {0x7b5c9bdd385d0516ull, 4, 0, 0, 0}, /* Hulk (rocket arm) */
    {0x8093204aea733daaull, 4, 0, 0, 0}, /* Factory Strider */
    {0x81cfb7520c2fd4eaull, 4, 0, 0, 0}, /* Charger (tier 3) */
    {0x82d7dbf36df2cd5dull, 4, 0, 0, 0}, /* Charger Behemoth (tier1) */
    {0x8372619b2702d743ull, 4, 0, 0, 0}, /* War Strider (left fusion cannon) */
    {0x8396bcd1003b7f46ull, 4, 0, 0, 0}, /* Impaler (tier1) */
    {0x843d18d4b5512b63ull, 5, 0, 0, 0}, /* Factory Strider cannon turret */
    {0x846bc06c6b213a06ull, 4, 0, 0, 0}, /* Hulk */
    {0x846fc796b658993dull, 5, 0, 0, 1}, /* Hive Lord (predator) */
    {0x848e53715479be04ull, 4, 0, 0, 0}, /* Rupture Charger (tier2) */
    {0x8612789d750e8d92ull, 5, 0, 0, 0}, /* Vox Engine (gun turret) */
    {0x8628b0f6e5129d2dull, 4, 0, 0, 0}, /* Dragonroach (tier 3) */
    {0x86f2a2d347c70074ull, 6, 0, 0, 1}, /* Hive Lord (l mandible) */
    {0x8f0f553c0726adbeull, 4, 0, 0, 0}, /* Dragonroach (tier 2) */
    {0x8fb47dd28b398cf7ull, 5, 0, 0, 0}, /* Annihilator Tank turret */
    {0x8fc2784308e9ba99ull, 4, 0, 0, 0}, /* Hulk (flag) */
    {0x909bffb60c2236f0ull, 5, 0, 0, 1}, /* Hive Lord (shard f 01) */
    {0x91ebd77931110afcull, 4, 2, 0, 1}, /* Heavy Devastator */
    {0x92674f050150fa24ull, 4, 0, 0, 0}, /* Hulk (Jet Brigade) */
    {0x95782440f640c3b4ull, 4, 0, 0, 0}, /* Spore Charger (predator) */
    {0x960b48a421a3faaaull, 4, 0, 0, 0}, /* Dragonroach */
    {0x96110f9d6b010e02ull, 4, 0, 0, 1}, /* Leviathan (cannon turret) */
    {0x9647b00cc3a9d36full, 4, 2, 0, 1}, /* Heavy Devastator shield (likely) */
    {0x965eae5a51acdd4aull, 4, 0, 0, 0}, /* Harvester */
    {0x96ba14c9ebb49ce1ull, 4, 0, 0, 0}, /* Hulk */
    {0x970810405c11ea79ull, 4, 0, 0, 0}, /* Hulk Scorcher (Ivory Legion) */
    {0x9926876b2375a1bbull, 4, 0, 0, 0}, /* Bunker Turret */
    {0x9ab036439f74c115ull, 4, 0, 0, 0}, /* War Strider (right fusion cannon) */
    {0x9b6c199030d86085ull, 4, 0, 0, 0}, /* Emplacement base */
    {0x9b9e22b1fbf4aeadull, 4, 2, 0, 1}, /* Heavy Devastator (Incineration Corps) */
    {0x9e2e17f2ccccafddull, 4, 0, 0, 0}, /* Bile Titan */
    {0xa05bd1ec67b3ac4cull, 4, 0, 0, 0}, /* Charger */
    {0xa25f9da353c6b87dull, 5, 0, 0, 1}, /* Hive Lord (tier2) */
    {0xa268efcfd5960e5bull, 4, 0, 0, 0}, /* Charger Behemoth (tier3) */
    {0xa5b106ba5d813094ull, 5, 0, 0, 1}, /* Hive Lord (l leg) */
    {0xa9825f1cf370258dull, 4, 0, 0, 0}, /* Charger Behemoth (tier 1) */
    {0xa98f8b559c7993d8ull, 3, 0, 0, 0}, /* Automaton HMG Emplacement */
    {0xaa4668216fb9dc7eull, 4, 0, 0, 0}, /* Dragonroach (tier1) */
    {0xabdb2e2a0479d8caull, 5, 0, 0, 0}, /* Cannon Turret */
    {0xabdc3c3c4eb8e1eeull, 5, 0, 0, 0}, /* Vox Engine (sarcophagus) */
    {0xae63e525853d7044ull, 2, 0, 0, 1}, /* Devastator */
    {0xaeaef7a1851e6c9dull, 4, 0, 0, 0}, /* Anti-Air Emplacement */
    {0xb16493b009eec762ull, 4, 0, 0, 0}, /* Hulk Scorcher */
    {0xb51014ff0536c61dull, 4, 0, 0, 0}, /* Spore Charger (tier 3) */
    {0xb64245d92dd8fa1aull, 5, 0, 0, 0}, /* Tank (machine gun) */
    {0xb69a85547b03e00bull, 4, 0, 0, 0}, /* Charger (tier1) */
    {0xb7c25339a05a04c4ull, 4, 0, 0, 0}, /* Impaler (tier2) */
    {0xb8580cac32214fc0ull, 5, 0, 0, 0}, /* Annihilator Tank turret */
    {0xb8a9c5e5ca2bed52ull, 4, 2, 0, 1}, /* Heavy Devastator (Jet Brigade) */
    {0xb92435fbf60f0748ull, 4, 2, 0, 1}, /* Heavy Devastator */
    {0xb940c889d77f8219ull, 4, 0, 0, 0}, /* Hulk (jetpack) */
    {0xb96035bf3708da51ull, 4, 0, 0, 0}, /* Hulk (Incineration Corps) */
    {0xbb37f12d0f46690full, 4, 0, 0, 0}, /* Hulk (buzzsaw arm) */
    {0xbc242702fb46b7e7ull, 5, 0, 0, 0}, /* Vox Engine */
    {0xbe8fe6b6d1f66828ull, 2, 0, 0, 1}, /* Rocket Devastator (Jet Brigade) */
    {0xc626d2bb495a202dull, 2, 0, 0, 1}, /* Devastator (Iron Fleet) */
    {0xc6449ffd9ea3779cull, 5, 0, 0, 0}, /* Shredder Tank */
    {0xc89ed7ac3e425b25ull, 4, 0, 0, 0}, /* Hulk (buzzsaw arm) */
    {0xc9a50ad41ba6e366ull, 4, 0, 0, 0}, /* Charger (tier3) */
    {0xcb0ac45550e3fa08ull, 4, 0, 0, 0}, /* Charger Behemoth (tier2) */
    {0xcbddb06fa202b2a4ull, 5, 0, 0, 1}, /* Hive Lord (shard b 02) */
    {0xcbf1826547aa60ecull, 4, 0, 0, 0}, /* Rupture Charger (tier1) */
    {0xcd28a27a79be53d5ull, 5, 0, 0, 0}, /* Command Bunker MG turret */
    {0xcecd6979cf7bb0f2ull, 5, 0, 0, 0}, /* Annihilator Tank turret */
    {0xd26d4b7d4166dbe1ull, 4, 0, 0, 0}, /* Impaler (tier 2) */
    {0xd37e8d120d2836e3ull, 4, 0, 0, 0}, /* Factory Strider */
    {0xd3cd6f0ca83bb51eull, 4, 0, 0, 1}, /* Reinforced Scout Strider (cabin) */
    {0xd44584b9b341f2ddull, 5, 0, 0, 1}, /* Hive Lord (tier 1) */
    {0xd465d9c7f77a07cbull, 5, 0, 0, 1}, /* Hive Lord */
    {0xd627f630fb6cad19ull, 4, 0, 0, 0}, /* Spore Charger (tier2) */
    {0xd63fcbff0851b7afull, 4, 0, 0, 0}, /* Harvester */
    {0xd6ad92ab466a4014ull, 2, 0, 0, 1}, /* Devastator (heavy weapon) (Ivory Legion) */
    {0xdb6181255b9b4497ull, 4, 0, 0, 0}, /* Rupture Charger (tier 3) */
    {0xdb7139323c40ae6full, 2, 0, 0, 1}, /* Rocket Devastator */
    {0xdb90077e76faa025ull, 5, 0, 1, 0}, /* Dropship */
    {0xdcf8e74212fbee3bull, 4, 0, 0, 0}, /* Impaler */
    {0xded63b68585fa88eull, 4, 0, 0, 0}, /* Spore Charger (gloom) */
    {0xdfb610642eff47d7ull, 4, 2, 0, 1}, /* Conflagration Devastator (scattergun) */
    {0xe0353177f1329573ull, 4, 2, 0, 1}, /* Devastator (shotgun) (Ivory Legion) / Conflagration Devastator */
    {0xe3c3cba17ecc82bbull, 4, 0, 0, 0}, /* Charger Behemoth (predator) */
    {0xe44ec9f9b3fe1d2aull, 4, 0, 0, 0}, /* Hulk Scorcher */
    {0xe5b14182b25f7f7dull, 2, 0, 0, 1}, /* Reinforced Scout Strider (rocket rack) */
    {0xe7074f10233cd0b8ull, 10, 0, 1, 0}, /* Illuminate Overship */
    {0xed1b320d618b35a2ull, 2, 0, 0, 1}, /* Devastator (shotgun) */
    {0xee00bfe8ff769f70ull, 4, 0, 0, 1}, /* Scout Strider (front plate) */
    {0xee74e10e8693a124ull, 4, 0, 0, 0}, /* Impaler (tier 3) */
    {0xef04cb84d097a497ull, 4, 0, 0, 0}, /* Spore Burst Bile Titan */
    {0xef3129d9dbef6503ull, 4, 0, 0, 0}, /* Rupture Charger (tier 1) */
    {0xef570293245a17c2ull, 4, 0, 0, 0}, /* War Strider */
    {0xf196069e7e14c497ull, 4, 0, 0, 1}, /* Leviathan (cannon turret) */
    {0xf22d027b37bef107ull, 4, 0, 0, 1}, /* Leviathan */
    {0xf2881f5807348116ull, 5, 0, 0, 0}, /* Minigun (Factory Strider / Vox Engine) */
    {0xf4ceeaf35ee84f15ull, 2, 0, 0, 1}, /* Devastator (heavy weapon) (Iron Fleet) */
    {0xf735a51a991e4bdaull, 5, 0, 1, 0}, /* Warp Ship */
    {0xf75a20ca493f7407ull, 5, 0, 0, 0}, /* Annihilator Tank */
    {0xf8131632aa867107ull, 3, 0, 0, 1}, /* Scout Strider */
    {0xf8b5a81a86d5d4ebull, 4, 2, 0, 1}, /* Heavy Devastator */
    {0xf8fd2aad1cff629full, 4, 0, 0, 0}, /* Spore Charger (tier 1) */
    {0xf93ec7e4b88037b1ull, 4, 0, 0, 0}, /* Hulk Scorcher (Incineration Corps) */
    {0xf96257fcae258caaull, 4, 2, 0, 1}, /* Heavy Devastator (shield) */
    {0xfa7a1664fbc642bdull, 2, 0, 0, 1}, /* Rocket Devastator (Incineration Corps) */
    {0xfa91c6c1d9d68536ull, 5, 0, 0, 1}, /* Hive Lord (gloom) */
    {0xfd2e34a1b1c6a4d3ull, 4, 0, 0, 0}, /* Rupture Charger (tier3) */
    {0xfd5247653c897803ull, 4, 0, 0, 0}, /* Charger Behemoth */
    {0xfd7cb6955092ded7ull, 2, 0, 0, 1}, /* Devastator (Incineration Corps) */
    {0xfeb484ee972469f7ull, 5, 2, 0, 1}, /* Incendiary MG Devastator (shield) */
    {0xfecada76a501af4cull, 5, 0, 0, 1}, /* Hive Lord (shard b 01) */
    {0xff5cc825b9571052ull, 4, 0, 0, 0}, /* Mortar Emplacement */
    {0xff922fb58cf3c898ull, 4, 0, 0, 0}, /* Charger (gloom) */
};
enum Kind : uint8_t { kind_none, kind_rifleman, kind_leader, kind_medic, kind_specialist };
struct TypeKind { uint64_t type; uint8_t kind; };
/* The SEAF soldier entity types. */
inline constexpr TypeKind trooper_types[] = {
    {0x75f7e96af7dcd303ull, kind_rifleman},
    {0x6b22ae8e5f669d4full, kind_rifleman},
    {0xa00331f24deef2eeull, kind_rifleman},
    {0x548136f66f5c9b5cull, kind_rifleman},
    {0xbcfc57848f206106ull, kind_leader},
    {0x78dabc7344e50234ull, kind_leader},
    {0x14453b8fcb040099ull, kind_medic},
    {0x6fb1e73e00a84329ull, kind_medic},
    {0xc47287d738be91c3ull, kind_medic},
    {0xbfb5c88d557595d8ull, kind_specialist},
    {0xa6dcc225e1263606ull, kind_specialist},
};
/* Civilians (the other friendly NPCs; soldiers are in trooper_types). */
inline constexpr uint64_t civilian_types[] = {
    0x4abcf54464695efaull,
    0x021eaecf4ca267dcull,
    0x0e37a0fa0a978620ull,
    0x111beed56922bf4cull,
    0x341af8820251a624ull,
    0x353c5d1070126899ull,
    0x4d19a06b81fa744aull,
    0x674fb0849f8a1140ull,
    0x6b09879e8677752dull,
    0x8661ca5cf58d8162ull,
    0x8d435a5c9a304215ull,
    0x9402b0fc52136a70ull,
    0xc2d93163fdbb14a1ull,
    0xcc16ff3a5eeb6d83ull,
    0xd5a6aba03479cfb8ull,
    0xe515a723de95dc3dull,
    0xf903a153f47ad10full,
};
struct Sentry { uint64_t type; float height; uint8_t skip; float radius = 0.5f; };
/* Sentries, as bodies to keep out of the line of fire. height 0: the default 1.8 m. skip: a gun on a pod or vehicle. */
inline constexpr Sentry sentry_types[] = {
    {0xed13ddc480ec6910ull, 1.8f, 0, 15.0f}, /* FX-12, include the entire dome */
    {0x0e977c49db7604f9ull, 2.3f, 0, 2.0f},  /* E/MG-101 HMG Emplacement */
    {0x2b11c9e4980ec479ull, 2.3f, 0, 2.0f},  /* E/AT-12 Anti-Tank Emplacement */
    {0x299c0d3dfd2f0994ull, 1.8f, 0},       /* A/GM-17 Gas Mortar Sentry */
    {0x37cde43876ba26bbull, 0.0f, 0}, /* Machine Gun Sentry */
    {0xef85d6cf58e31d70ull, 0.0f, 0}, /* Gatling Sentry */
    {0x54d86057f5dacfb9ull, 0.0f, 0}, /* Autocannon Sentry */
    {0x37079568dc86e9c6ull, 0.0f, 0}, /* Rocket Sentry */
    {0x56070f36cfffa8a8ull, 0.0f, 0}, /* Laser Sentry */
    {0x820cc3bafe962858ull, 0.0f, 0}, /* Flame Sentry */
    {0x74599e56f72f9d7eull, 3.0f, 0}, /* Tesla Tower */
    {0x51a0812e3bce2d74ull, 0.0f, 0}, /* Mortar Sentry */
    {0xb2053a1838092f8bull, 0.0f, 0}, /* EMS Mortar Sentry */
    {0x73681ffd58fa1a90ull, 0.0f, 1}, /* Resupply Pod Gun */
    {0x4df41f84668d07fbull, 0.0f, 0}, /* Supply FRV Gun */
};
struct Named { uint64_t type; const char* name; };
/* The stock SEAF weapons (their muzzle part's second axis runs along the barrel). */
inline constexpr Named stock_weapons[] = {
    {0x3357eebb0184fdeeull, "AR-23P Liberator Penetrator"},
    {0xca4bbef63c869c18ull, "SMG (12x25mm)"},
    {0x587878fb76f4b9b1ull, "rifle (8x60mm)"},
    {0x5c54e81a4aaa31fcull, "EAT-17"},
};
/* Structures an EAT destroys. */
inline constexpr Named eat_structures[] = {
    {0xa57ae2a703c02899ull, "Automaton Fabricator"},
    {0x5c9fb9272608b8dcull, "Automaton Fabricator (static)"},
    {0xa2a86454f67fbc47ull, "Bulk Fabricator"},
    {0x2e454bd4d24eb04aull, "Bug Hole (small)"},
    {0xa83587cbff25c79eull, "Bug Hole (medium)"},
    {0x3b3327050e8c2c23ull, "Bug Hole (ceiling)"},
    {0xd6a27adb179ad4ffull, "Bug Hole (large)"},
    {0x095686275a113614ull, "Shrieker Nest"},
    {0xaa28caf964d05500ull, "Spore Spewer"},
    {0x0883366204e1ccc5ull, "Gazer"},
    {0x14a5d7e66f994a69ull, "Lightning Spire"},
    {0x01fe503dcd17847bull, "Warp Gateway"},
};
/* Structures SEAF weapons cannot damage at all. */
inline constexpr Named immune_structures[] = {
    {0x2670e0047b2eb409ull, "Detector Tower"},
};
/* The other objective structures. */
inline constexpr Named other_structures[] = {
    {0xd38424635441103full, "Automaton Fabricator (marker)"},
    {0xa8ae6952b375ef6cull, "Gunship Facility"},
    {0xcdb573e646581547ull, "Stratagem Jammer"},
    {0x6e499c5c95b019fcull, "Command Bunker"},
    {0x1448d494665d01a0ull, "Gazer Spire"},
    {0x1445df29152c9be2ull, "Cognitive Disruptor"},
    {0x4e6a3daf2d221aa5ull, "Transmission Tower"},
    {0x6838d8c197cc9c78ull, "Orbital Cannon"},
    {0x5fbf41e3daedc606ull, "Air Base Control Tower"},
    {0xb8fe3a0fe1a58465ull, "Supply Stockpile"},
    {0xdd2dac48bc52d2beull, "Spore Lung"},
    {0xe979fe35857c54d9ull, "Terminid Control System tower"},
    {0x06d3c4720e642fc1ull, "Hatchery egg"},
    {0x691d6c666bfaccf5ull, "Monolith"},
};
inline constexpr uint64_t avatar_type = 0x4d1c334d294dfa97ull;      /* a Helldiver */
inline constexpr uint64_t strider_rider_type = 0xfb9937035d652c43ull; /* the Scout Strider's pilot */
inline constexpr uint64_t eat_type = 0x5c54e81a4aaa31fcull;          /* EAT-17 */
}
