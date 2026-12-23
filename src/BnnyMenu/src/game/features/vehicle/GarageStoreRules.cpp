#include "GarageStoreRules.hpp"

#include "core/util/Joaat.hpp"

namespace BnnyMenu::Features
{
	// func_1327 case labels from am_mp_*_garage, deduplicated. These are the
	// models the garage only stores when Player_Vehicle already names the
	// player, i.e. when the car is their own active PV. A gift is untagged,
	// so the store is refused before the slot picker opens.
	bool IsPurchaseGatedVehicleModel(std::uint32_t model)
	{
		static constexpr joaat_t kGated[] = {
			"adder"_J, "bullet"_J, "carbonizzare"_J, "cheetah"_J, "cogcabrio"_J, "coquette"_J,
			"entityxf"_J, "exemplar"_J, "feltzer2"_J, "infernus"_J, "jb700"_J, "monroe"_J, "ninef"_J,
			"ninef2"_J, "rapidgt2"_J, "rapidgt"_J, "stinger"_J, "stingergt"_J, "superd"_J, "vacca"_J,
			"ztype"_J, "akuma"_J, "bati"_J, "bati2"_J, "double"_J, "hexer"_J, "elegy2"_J, "khamelion"_J,
			"hotknife"_J, "carbonrs"_J, "voltic"_J, "comet2"_J, "surano"_J, "banshee"_J, "blazer3"_J,
			"jester"_J, "massacro"_J, "turismor"_J, "zentorno"_J, "huntley"_J, "alpha"_J, "paradise"_J,
			"bifta"_J, "kalahari"_J, "btype"_J, "thrust"_J, "dubsta3"_J, "blade"_J, "glendale"_J,
			"rhapsody"_J, "warrener"_J, "panto"_J, "pigalle"_J, "coquette2"_J, "monster"_J,
			"sovereign"_J, "innovation"_J, "hakuchou"_J, "furoregt"_J, "boxville4"_J, "casco"_J,
			"dinghy3"_J, "enduro"_J, "gburrito2"_J, "guardian"_J, "hydra"_J, "insurgent"_J,
			"insurgent2"_J, "kuruma"_J, "kuruma2"_J, "lectro"_J, "mule3"_J, "savage"_J, "technical"_J,
			"valkyrie"_J, "velum2"_J, "blista2"_J, "dodo"_J, "dukes"_J, "marshall"_J, "stalion"_J,
			"submersible2"_J, "blista3"_J, "buffalo3"_J, "dominator2"_J, "dukes2"_J, "gauntlet2"_J,
			"stalion2"_J, "blimp2"_J, "jester2"_J, "massacro2"_J, "ratloader2"_J, "slamvan"_J,
			"barracks3"_J, "slamvan2"_J, "brawler"_J, "chino"_J, "coquette3"_J, "feltzer3"_J, "luxor2"_J,
			"osiris"_J, "swift2"_J, "t20"_J, "toro"_J, "vindicator"_J, "virgo"_J, "windsor"_J,
			"faction"_J, "moonbeam"_J, "faction2"_J, "buccaneer2"_J, "chino2"_J, "moonbeam2"_J,
			"primo2"_J, "voodoo"_J, "btype2"_J, "lurcher"_J, "faction3"_J, "minivan2"_J, "sabregt2"_J,
			"slamvan3"_J, "tornado5"_J, "virgo2"_J, "virgo3"_J, "baller3"_J, "baller4"_J, "baller5"_J,
			"baller6"_J, "cog55"_J, "cog552"_J, "cognoscenti"_J, "cognoscenti2"_J, "mamba"_J,
			"nightshade"_J, "schafter3"_J, "schafter5"_J, "schafter4"_J, "schafter6"_J, "verlierer2"_J,
			"tampa"_J, "banshee2"_J, "sultanrs"_J, "btype3"_J, "bestiagts"_J, "brickade"_J, "fmj"_J,
			"nimbus"_J, "pfister811"_J, "prototipo"_J, "rumpo3"_J, "seven70"_J, "tug"_J, "volatus"_J,
			"windsor2"_J, "xls"_J, "xls2"_J, "reaper"_J, "le7b"_J, "omnis"_J, "tropos"_J, "brioso"_J,
			"trophytruck"_J, "trophytruck2"_J, "contender"_J, "cliffhanger"_J, "bf400"_J, "tyrus"_J,
			"sheava"_J, "rallytruck"_J, "tampa2"_J, "gargoyle"_J, "lynx"_J, "avarus"_J, "blazer4"_J,
			"chimera"_J, "daemon2"_J, "defiler"_J, "esskey"_J, "faggio3"_J, "faggio"_J, "hakuchou2"_J,
			"manchez"_J, "nightblade"_J, "raptor"_J, "ratbike"_J, "sanctus"_J, "shotaro"_J, "tornado6"_J,
			"vortex"_J, "wolfsbane"_J, "youga2"_J, "zombiea"_J, "zombieb"_J, "comet3"_J, "diablous"_J,
			"diablous2"_J, "elegy"_J, "fcr"_J, "fcr2"_J, "italigtb"_J, "italigtb2"_J, "nero"_J,
			"nero2"_J, "penetrator"_J, "specter"_J, "specter2"_J, "tempesta"_J, "blazer5"_J,
			"boxville5"_J, "dune4"_J, "dune5"_J, "phantom2"_J, "ruiner2"_J, "ruiner3"_J, "technical2"_J,
			"voltic2"_J, "wastelander"_J, "gp1"_J, "infernus2"_J, "ruston"_J, "turismo2"_J, "ardent"_J,
			"vagner"_J, "cheetah2"_J, "nightshark"_J, "torero"_J, "xa21"_J, "apc"_J, "halftrack"_J,
			"dune3"_J, "trailersmall2"_J, "insurgent3"_J, "technical3"_J, "oppressor"_J, "tampa3"_J,
			"cyclone"_J, "rapidgt3"_J, "retinue"_J, "visione"_J, "vigilante"_J, "deluxo"_J,
			"stromberg"_J, "riot2"_J, "chernobog"_J, "khanjali"_J, "akula"_J, "thruster"_J, "barrage"_J,
			"volatol"_J, "comet4"_J, "neon"_J, "streiter"_J, "sentinel3"_J, "yosemite"_J, "sc1"_J,
			"autarch"_J, "gt500"_J, "hustler"_J, "revolter"_J, "pariah"_J, "raiden"_J, "savestra"_J,
			"riata"_J, "hermes"_J, "comet5"_J, "z190"_J, "viseris"_J, "kamacho"_J, "gb200"_J,
			"fagaloa"_J, "ellie"_J, "issi3"_J, "michelli"_J, "flashgt"_J, "hotring"_J, "tezeract"_J,
			"tyrant"_J, "dominator3"_J, "taipan"_J, "entity2"_J, "jester3"_J, "cheburek"_J, "caracara"_J,
			"seasparrow"_J, "mule4"_J, "pounder2"_J, "speedo4"_J, "oppressor2"_J, "scramjet"_J,
			"freecrawler"_J, "menacer"_J, "patriot2"_J, "stafford"_J, "swinger"_J, "terbyte"_J,
			"strikeforce"_J, "pbus2"_J, "blimp3"_J, "clique"_J, "deveste"_J, "deviant"_J, "impaler"_J,
			"scarab"_J, "schlagen"_J, "toros"_J, "vamos"_J, "tulip"_J, "monster3"_J, "impaler2"_J,
			"bruiser"_J, "cerberus"_J, "dominator4"_J, "imperator"_J, "issi4"_J, "italigto"_J,
			"deathbike"_J, "slamvan4"_J, "brutus"_J, "imperator2"_J, "imperator3"_J, "deathbike3"_J,
			"deathbike2"_J, "impaler3"_J, "brutus2"_J, "bruiser2"_J, "slamvan5"_J, "issi5"_J,
			"monster4"_J, "scarab2"_J, "cerberus2"_J, "dominator5"_J, "zr3802"_J, "impaler4"_J,
			"brutus3"_J, "bruiser3"_J, "slamvan6"_J, "issi6"_J, "monster5"_J, "scarab3"_J, "cerberus3"_J,
			"dominator6"_J, "zr3803"_J, "rcbandito"_J, "zr380"_J, "caracara2"_J, "drafter"_J,
			"dynasty"_J, "gauntlet3"_J, "gauntlet4"_J, "hellion"_J, "issi7"_J, "krieger"_J, "locust"_J,
			"nebula"_J, "neo"_J, "novak"_J, "s80"_J, "thrax"_J, "zion3"_J, "zorrusso"_J, "emerus"_J,
			"peyote2"_J, "rrocket"_J, "paragon"_J, "paragon2"_J, "jugular"_J, "asbo"_J, "kanjo"_J,
			"formula"_J, "imorgon"_J, "komoda"_J, "manana2"_J, "rebla"_J, "sugoi"_J, "youga3"_J,
			"zhaba"_J, "vstr"_J, "everon"_J, "sultan2"_J, "jb7002"_J, "outlaw"_J, "vagrant"_J,
			"stryder"_J, "retinue2"_J, "formula2"_J, "yosemite2"_J, "furia"_J, "gauntlet5"_J, "club"_J,
			"dukes3"_J, "yosemite3"_J, "peyote3"_J, "glendale2"_J, "penumbra2"_J, "landstalker2"_J,
			"seminole2"_J, "tigon"_J, "openwheel1"_J, "openwheel2"_J, "coquette4"_J, "manchez2"_J,
			"brioso2"_J, "winky"_J, "verus"_J, "alkonost"_J, "avisa"_J, "longfin"_J, "patrolboat"_J,
			"seasparrow2"_J, "seasparrow3"_J, "slamtruck"_J, "kosatka"_J, "toreador"_J, "italirsx"_J,
			"weevil"_J, "dinghy5"_J, "annihilator2"_J, "squaddie"_J, "veto"_J, "veto2"_J, "calico"_J,
			"comet6"_J, "cypher"_J, "dominator7"_J, "jester4"_J, "remus"_J, "vectre"_J, "zr350"_J,
			"warrener2"_J, "rt3000"_J, "futo2"_J, "tailgater2"_J, "sultan3"_J, "dominator8"_J, "euros"_J,
			"growler"_J, "previon"_J, "astron"_J, "baller7"_J, "buffalo4"_J, "comet7"_J, "deity"_J,
			"granger2"_J, "ignus"_J, "jubilee"_J, "patriot3"_J, "champion"_J, "youga4"_J, "zeno"_J,
			"cinquemila"_J, "reever"_J, "shinobi"_J, "iwagen"_J, "brioso3"_J, "corsita"_J, "draugur"_J,
			"greenwood"_J, "kanjosj"_J, "lm87"_J, "postlude"_J, "rhinehart"_J, "sm722"_J, "tenf"_J,
			"tenf2"_J, "torero2"_J, "vigero2"_J, "weevil2"_J, "ruiner4"_J, "sentinel4"_J, "omnisegt"_J,
			"streamer216"_J, "monstrociti"_J, "coureur"_J, "speedo5"_J, "turismo3"_J, "driftremus"_J,
			"drifteuros"_J, "driftfuto"_J, "driftjester"_J, "driftzr350"_J, "Police5"_J, "police4"_J,
			"baller8"_J, "lguard"_J, "cargobob5"_J, "URANUS"_J, "taco"_J, "predator"_J, "POLICEB2"_J,
			"HARDY"_J, "Minimus"_J, "warden"_J, "S95"_J, "ARBITERGT"_J, "astron2"_J, "CYCLONE2"_J,
			"ignus2"_J, "pranger"_J
		};

		for (const auto gated : kGated)
			if (gated == model)
				return true;

		return false;
	}
}
