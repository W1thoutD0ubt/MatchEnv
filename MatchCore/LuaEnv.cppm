module;

#define SOL_LUAJIT 1
#include <sol/sol.hpp>
#include <windows.h>
#include <cmath>
#include <limits>
#include <type_traits>

export module LuaEnv;

import index;
import Util;
import Global;

static sol::state lua;
static bool lua_initialized = false;

struct ZombieSpawnOptions
{
	sol::optional<float> X;
	sol::optional<int> BodyHealth;
	sol::optional<int> BodyMaxHealth;
	sol::optional<int> HelmHealth;
	sol::optional<int> HelmMaxHealth;
	sol::optional<int> ShieldHealth;
	sol::optional<int> ShieldMaxHealth;
	sol::optional<int> FlyingHealth;
	sol::optional<int> FlyingMaxHealth;
	sol::optional<bool> Hypnotized;
	sol::optional<int> AttributeCountdown;
};

template<typename T>
static T ReadZombieSpawnNumber(const sol::object& value, const char* field)
{
	if (value.get_type() != sol::type::number)
		throw sol::error(std::string("CreateZombie: ") + field + " must be a number");

	double number = value.as<double>();
	if (!std::isfinite(number)
		|| number < (std::numeric_limits<T>::lowest)()
		|| number > (std::numeric_limits<T>::max)())
		throw sol::error(std::string("CreateZombie: ") + field + " is out of range");

	if constexpr (std::is_integral_v<T>)
	{
		if (std::trunc(number) != number)
			throw sol::error(std::string("CreateZombie: ") + field + " must be an integer");
	}
	return static_cast<T>(number);
}

template<typename T>
static sol::optional<T> ReadZombieSpawnField(const sol::table& table, const char* field)
{
	sol::object value = table.raw_get<sol::object>(field);
	if (value.get_type() == sol::type::lua_nil)
		return sol::nullopt;

	if constexpr (std::is_same_v<T, bool>)
	{
		if (value.get_type() != sol::type::boolean)
			throw sol::error(std::string("CreateZombie: ") + field + " must be a boolean");
		return value.as<bool>();
	}
	else
		return ReadZombieSpawnNumber<T>(value, field);
}

static ZombieSpawnOptions ReadZombieSpawnOptions(sol::variadic_args args)
{
	ZombieSpawnOptions options;
	if (args.begin() == args.end())
		return options;

	sol::object value = *args.begin();
	if (value.get_type() == sol::type::lua_nil)
		return options;
	if (value.get_type() == sol::type::number)
	{
		options.X = ReadZombieSpawnNumber<float>(value, "X");
		return options;
	}
	if (value.get_type() != sol::type::table)
		throw sol::error("CreateZombie: fourth argument must be a number, table or nil");

	auto table = value.as<sol::table>();
	struct IntegerField
	{
		const char* name;
		sol::optional<int> ZombieSpawnOptions::* member;
	};
	static constexpr IntegerField integer_fields[] = {
		{ "BodyHealth", &ZombieSpawnOptions::BodyHealth },
		{ "BodyMaxHealth", &ZombieSpawnOptions::BodyMaxHealth },
		{ "HelmHealth", &ZombieSpawnOptions::HelmHealth },
		{ "HelmMaxHealth", &ZombieSpawnOptions::HelmMaxHealth },
		{ "ShieldHealth", &ZombieSpawnOptions::ShieldHealth },
		{ "ShieldMaxHealth", &ZombieSpawnOptions::ShieldMaxHealth },
		{ "FlyingHealth", &ZombieSpawnOptions::FlyingHealth },
		{ "FlyingMaxHealth", &ZombieSpawnOptions::FlyingMaxHealth },
		{ "AttributeCountdown", &ZombieSpawnOptions::AttributeCountdown }
	};
	for (const auto& entry : table)
	{
		bool known = false;
		if (entry.first.get_type() == sol::type::string)
		{
			auto key = entry.first.as<std::string>();
			known = key == "X" || key == "Hypnotized";
			for (const auto& field : integer_fields)
				if (key == field.name)
				{
					known = true;
					break;
				}
			if (!known)
				throw sol::error("CreateZombie: unknown option " + key);
		}
		else
			throw sol::error("CreateZombie: option keys must be strings");
	}

	options.X = ReadZombieSpawnField<float>(table, "X");
	options.Hypnotized = ReadZombieSpawnField<bool>(table, "Hypnotized");
	for (const auto& field : integer_fields)
		options.*(field.member) = ReadZombieSpawnField<int>(table, field.name);
	return options;
}

static void ApplyZombieSpawnOptions(PVZ::Zombie& zombie, const ZombieSpawnOptions& options)
{
	if (options.Hypnotized.has_value())
	{
		if (*options.Hypnotized)
			zombie.Hypnotize();
		else
			zombie.Hypnotized = false;
	}
	if (options.X.has_value()) zombie.X = *options.X;
	if (options.BodyHealth.has_value()) zombie.BodyHealth = *options.BodyHealth;
	if (options.BodyMaxHealth.has_value()) zombie.BodyMaxHealth = *options.BodyMaxHealth;
	if (options.HelmHealth.has_value()) zombie.HelmHealth = *options.HelmHealth;
	if (options.HelmMaxHealth.has_value()) zombie.HelmMaxHealth = *options.HelmMaxHealth;
	if (options.ShieldHealth.has_value()) zombie.ShieldHealth = *options.ShieldHealth;
	if (options.ShieldMaxHealth.has_value()) zombie.ShieldMaxHealth = *options.ShieldMaxHealth;
	if (options.FlyingHealth.has_value()) zombie.FlyingHealth = *options.FlyingHealth;
	if (options.FlyingMaxHealth.has_value()) zombie.FlyingMaxHealth = *options.FlyingMaxHealth;
	// Apply last so Hypnotize cannot overwrite the requested initial countdown.
	if (options.AttributeCountdown.has_value()) zombie.AttributeCountdown = *options.AttributeCountdown;
}

struct PlantSpawnOptions
{
	sol::optional<int> Hp;
	sol::optional<int> MaxHp;
	sol::optional<bool> Sleeping;
};

static PlantSpawnOptions ReadPlantSpawnOptions(sol::variadic_args args)
{
	PlantSpawnOptions options;
	if (args.size() == 0)
		return options;
	if (args.size() != 1)
		throw sol::error("CreatePlant: expected at most one options argument");
	sol::object value = *args.begin();
	if (value.get_type() == sol::type::lua_nil)
		return options;
	if (value.get_type() != sol::type::table)
		throw sol::error("CreatePlant: fourth argument must be a table or nil");

	auto table = value.as<sol::table>();
	for (const auto& entry : table)
	{
		if (entry.first.get_type() != sol::type::string)
			throw sol::error("CreatePlant: option keys must be strings");
		auto key = entry.first.as<std::string>();
		if (key != "Hp" && key != "MaxHp" && key != "Sleeping")
			throw sol::error("CreatePlant: unknown option " + key);
	}
	for (const char* field : { "Hp", "MaxHp" })
	{
		sol::object health = table.raw_get<sol::object>(field);
		if (health.get_type() == sol::type::lua_nil)
			continue;
		if (health.get_type() != sol::type::number)
			throw sol::error(std::string("CreatePlant: ") + field + " must be a number");
		double number = health.as<double>();
		if (!std::isfinite(number)
			|| number < (std::numeric_limits<int>::lowest)()
			|| number > (std::numeric_limits<int>::max)())
			throw sol::error(std::string("CreatePlant: ") + field + " is out of range");
		if (std::trunc(number) != number)
			throw sol::error(std::string("CreatePlant: ") + field + " must be an integer");
		if (std::string(field) == "Hp") options.Hp = static_cast<int>(number);
		else options.MaxHp = static_cast<int>(number);
	}
	sol::object sleeping = table.raw_get<sol::object>("Sleeping");
	if (sleeping.get_type() != sol::type::lua_nil)
	{
		if (sleeping.get_type() != sol::type::boolean)
			throw sol::error("CreatePlant: Sleeping must be a boolean");
		options.Sleeping = sleeping.as<bool>();
	}
	return options;
}

static void ApplyPlantSpawnOptions(PVZ::Plant& plant, const PlantSpawnOptions& options)
{
	if (options.Sleeping.has_value()) plant.SetSleeping(*options.Sleeping);
	if (options.Hp.has_value()) plant.Hp = *options.Hp;
	if (options.MaxHp.has_value()) plant.MaxHp = *options.MaxHp;
}

static int ReadVaseInteger(const sol::object& value, const char* field)
{
	if (value.get_type() != sol::type::number)
		throw sol::error(std::string("CreateVase: ") + field + " must be a number");
	double number = value.as<double>();
	if (!std::isfinite(number)
		|| number < (std::numeric_limits<int>::lowest)()
		|| number > (std::numeric_limits<int>::max)())
		throw sol::error(std::string("CreateVase: ") + field + " is out of range");
	if (std::trunc(number) != number)
		throw sol::error(std::string("CreateVase: ") + field + " must be an integer");
	return static_cast<int>(number);
}

static Creator::VaseCreateInfo ReadVaseOptions(int row, int column, sol::variadic_args args)
{
	if (args.size() != 1 || (*args.begin()).get_type() != sol::type::table)
		throw sol::error("CreateVase: third argument must be an options table");

	auto table = (*args.begin()).as<sol::table>();
	Creator::VaseCreateInfo info{ row, column, VaseContent::None,
		VaseSkin::VaseSkinUnknow, ZombieType::Zombie, SeedType::Peashooter, 0 };
	for (const auto& entry : table)
	{
		if (entry.first.get_type() != sol::type::string)
			throw sol::error("CreateVase: option keys must be strings");
		auto key = entry.first.as<std::string>();
		if (key != "Plant" && key != "Zombie" && key != "Sun" && key != "Skin")
			throw sol::error("CreateVase: unknown option " + key);
	}

	struct ContentField
	{
		const char* name;
		VaseContent::VaseContent content;
	};
	static constexpr ContentField content_fields[] = {
		{ "Plant", VaseContent::Plant },
		{ "Zombie", VaseContent::Zombie },
		{ "Sun", VaseContent::Sun }
	};
	for (const auto& field : content_fields)
	{
		sol::object value = table.raw_get<sol::object>(field.name);
		if (value.get_type() == sol::type::lua_nil)
			continue;
		if (info.content != VaseContent::None)
			throw sol::error("CreateVase: specify at most one of Plant, Zombie and Sun");
		int number = ReadVaseInteger(value, field.name);
		info.content = field.content;
		switch (field.content)
		{
		case VaseContent::Plant: info.plant = static_cast<SeedType::SeedType>(number); break;
		case VaseContent::Zombie: info.zombie = static_cast<ZombieType::ZombieType>(number); break;
		case VaseContent::Sun: info.sun = number; break;
		}
	}

	sol::object skin = table.raw_get<sol::object>("Skin");
	if (skin.get_type() != sol::type::lua_nil)
	{
		if (skin.get_type() != sol::type::string)
			throw sol::error("CreateVase: Skin must be a string");
		auto name = skin.as<std::string>();
		if (name == "normal") info.skin = VaseSkin::VaseSkinUnknow;
		else if (name == "leaf") info.skin = VaseSkin::VaseSkinLeaf;
		else if (name == "zombie") info.skin = VaseSkin::VaseSkinZombie;
		else throw sol::error("CreateVase: Skin must be normal, leaf or zombie");
	}
	return info;
}

export void LuaEnvInit();
export void LuaCallOnMatchInit()
{
	lua["OnMatchInit"]();
}
export void LuaCallOnPreMatch()
{
	lua["OnPreMatch"]();
}
export void LuaCallOnMatchUpdate()
{
	lua["OnMatchUpdate"]();
}
export void LuaCallOnTeamEliminated(int row)
{
	lua["OnTeamEliminated"](row);
}
export void LuaCallOnTerminate(bool plant_won)
{
	auto challenge = PVZ::GetBoard().GetChallenge();
	challenge.State = ChallengeState::BARLEYMATCH_AFTERMATCH;
	challenge.AttributeCountdown = 1;
	lua["OnTerminate"](plant_won);
}

void LuaEnvInit()
{
	if (lua_initialized)
		return;

	lua.open_libraries(
		sol::lib::base,
		sol::lib::package,
		sol::lib::coroutine,
		sol::lib::string,
		sol::lib::os,
		sol::lib::math,
		sol::lib::table,
		sol::lib::debug,
		sol::lib::io
	);

	lua.set_function("CreatePlant", [](int type, int row, int column, sol::variadic_args args) {
		auto options = ReadPlantSpawnOptions(args);
		auto plant = Creator::CreatePlant(static_cast<SeedType::SeedType>(type), row, column);
		if (isIZMode)
			plant.SetStatic();
		ApplyPlantSpawnOptions(plant, options);
		return plant;
	});

	lua.set_function("CreateZombie", [](int type, int row, int column, sol::variadic_args args) {
		auto options = ReadZombieSpawnOptions(args);
		auto zombie = Creator::CreateZombie(static_cast<ZombieType::ZombieType>(type), row, column);
		ApplyZombieSpawnOptions(zombie, options);
		return zombie;
	});

	lua.set_function("ClearPlants", []() {
		for (auto plant : PVZ::GetBoard().GetAllPlants())
			plant.Remove();
	});

	lua.set_function("CreateIZBrain", [](int row, sol::optional<int> column) {
		return Creator::CreateIZBrain(row, column.value_or(0));
	});

	lua.set_function("CreateRake", [](int row, int column) {
		return Creator::CreateRake(row, column);
	});

	lua.set_function("CreateLadder", [](int row, int column) {
		return Creator::CreateLadder(row, column);
	});

	lua.set_function("CreateVase", [](int row, int column, sol::variadic_args args) {
		return Creator::CreateVase(ReadVaseOptions(row, column, args));
	});

	lua.set_function("HasZombie", []() {
		return PVZ::GetBoard().ZombiesCount > 0;
	});

	lua.set_function("Terminate", [](sol::optional<bool> plant_won) {
		LuaCallOnTerminate(plant_won.value_or(false));
	});

	lua.set_function("exit", []() {
		ExitProcess(0);
	});

	struct MatchProxy {};
	auto ut = lua.new_usertype<MatchProxy>("Match", sol::no_constructor);
	ut["StateCountdown"] = sol::property(
		[](MatchProxy&) -> int {
			return PVZ::GetBoard().GetChallenge().AttributeCountdown;
		},
		[](MatchProxy&, int v) {
			PVZ::GetBoard().GetChallenge().AttributeCountdown = v;
		}
	);
	ut["PrimaryCounter"] = sol::property(
		[](MatchProxy&) -> int {
			return PVZ::GetBoard().PlayingTime;
		},
		[](MatchProxy&, int v) {
			PVZ::GetBoard().PlayingTime = v;
		}
	);
	ut["SecondaryCounter"] = sol::property(
		[](MatchProxy&) -> int {
			return PVZ::GetBoard().GetChallenge().ConveyorCountdown;
		},
		[](MatchProxy&, int v) {
			PVZ::GetBoard().GetChallenge().ConveyorCountdown = v;
		}
	);
	ut["TertiaryCounter"] = sol::property(
		[](MatchProxy&) -> int {
			return PVZ::GetBoard().GetChallenge().LevelProcess;
		},
		[](MatchProxy&, int v) {
			PVZ::GetBoard().GetChallenge().LevelProcess = v;
		}
	);
	ut["Round"] = sol::property(
		[](MatchProxy&) -> int {
			return PVZ::GetBoard().GetChallenge().Round;
		},
		[](MatchProxy&, int v) {
			PVZ::GetBoard().GetChallenge().Round = v;
		}
	);
	ut["RowsPerRound"] = sol::property(
		[](MatchProxy&) -> int {
			return row_per_round;
		}
	);
	ut["ProcessIndex"] = sol::property(
		[](MatchProxy&) -> int {
			return PVZ::Memory::ReadMemory<uint8_t>(PVZ::GetPVZApp().GetBaseAddress() + 0x88E);
		}
	);
	lua["Match"] = MatchProxy{};

	std::string config_path = GetWorkingDirName("MatchConfig.lua");
	lua.script_file(config_path);

	sol::protected_function_result result = lua["isPoolEnabled"]();
	if (!result.valid() || result.get_type() != sol::type::boolean)
	{
		sol::error err = result;
		MessageBoxA(NULL, err.what(), "isPoolEnabled 存在异常", MB_ICONERROR);
		ExitProcess(1);
	}
	isPoolEnabled = result.get<bool>();

	sol::protected_function_result result2 = lua["isAutoMode"]();
	if (!result2.valid() || result2.get_type() != sol::type::boolean)
	{
		sol::error err = result2;
		MessageBoxA(NULL, err.what(), "isAutoMode 存在异常", MB_ICONERROR);
		ExitProcess(1);
	}
	isAutoMode = result2.get<bool>();

	sol::protected_function_result result3 = lua["getAccelerationFactor"]();
	if (!result3.valid() || result3.get_type() != sol::type::number)
	{
		sol::error err = result3;
		MessageBoxA(NULL, err.what(), "getAccelerationFactor 存在异常", MB_ICONERROR);
		ExitProcess(1);
	}
	accelerationFactor = result3.get<uint32_t>();

	sol::protected_function_result result4 = lua["shouldDrawBoard"]();
	if (!result4.valid() || result4.get_type() != sol::type::boolean)
	{
		sol::error err = result4;
		MessageBoxA(NULL, err.what(), "shouldDrawBoard 存在异常", MB_ICONERROR);
		ExitProcess(1);
	}
	shouldDrawBoard = result4.get<bool>();

	sol::protected_function_result result5 = lua["isIZMode"]();
	if (!result5.valid() || result5.get_type() != sol::type::boolean)
	{
		sol::error err = result5;
		MessageBoxA(NULL, err.what(), "isIZMode 存在异常", MB_ICONERROR);
		ExitProcess(1);
	}
	isIZMode = result5.get<bool>();

	lua_initialized = true;
}
