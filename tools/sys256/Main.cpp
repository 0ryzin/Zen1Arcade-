// SPDX-License-Identifier: GPL-3.0-or-later
// Zen1 code; links Play! (BSD-2-Clause, Copyright (c) 2006-2026 Jean-Philip Desjardins).
// Zen1 System 256 probe: boots a Namco System 246/256 game with Play!'s core
// (BSD-2-Clause, Jean-Philip Desjardins) the way its arcade driver does, with
// no window and no renderer, and reports how far it gets.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include "PS2VM.h"
#include "PS2VM_Preferences.h"
#include "AppConfig.h"
#include "DefaultAppConfig.h"
#include "gs/GSH_Null.h"
#include "GSH_OpenGL_Headless.h"
#include <cstdlib>
#include <map>
#include <sstream>
#include <vector>
#include "ControllerInfo.h"
#include "PH_Generic.h"
#include "ee/PS2OS.h"
#include "iop/IopBios.h"
#include "../../Source/ui_shared/ArcadeDefinition.h"
#include "../../Source/ui_shared/arcadedrivers/NamcoSys246Driver.h"

int main(int argc, char** argv)
{
	if(argc < 3)
	{
		std::fprintf(stderr, "usage: zen1probe ARCADEROMS_DIR SECONDS\n");
		return 2;
	}
	const int seconds = atoi(argv[2]);

	ARCADE_MACHINE_DEF def;
	def.id = "superdbz";
	def.name = "Super Dragon Ball Z";
	def.driver = ARCADE_MACHINE_DEF::DRIVER::NAMCO_SYSTEM_246;
	def.dongleFileName = "db1verb.ic002";
	def.cdvdFileName = "db1.chd";
	def.eeFreqScaleNumerator = 4;
	def.eeFreqScaleDenominator = 3;
	def.boot = "ac0:DBALOAD";

	CPS2VM vm;
	vm.Initialize();
	CAppConfig::GetInstance().SetPreferencePath(PREF_PS2_ARCADEROMS_DIRECTORY, fs::path(argv[1]));
	const char* dump = std::getenv("ZEN1_PROBE_DUMP");  // e.g. /tmp/s256/frame_
	const int every = std::getenv("ZEN1_PROBE_EVERY") ? std::atoi(std::getenv("ZEN1_PROBE_EVERY")) : 300;
	if(std::getenv("ZEN1_PROBE_NULL")) vm.CreateGSHandler(CGSH_Null::GetFactoryFunction());
	else vm.CreateGSHandler(CGSH_OpenGL_Headless::GetFactoryFunction(640, 480, dump ? dump : "/tmp/frame_", dump ? every : 0));
	vm.CreatePadHandler(CPH_Generic::GetFactoryFunction());
	std::atomic<int> frames{0}, flips{0};
	auto c1 = vm.OnNewFrame.Connect([&] { ++frames; });
	auto c2 = vm.GetGSHandler()->OnFlipComplete.Connect([&] { ++flips; });

	vm.Pause();
	vm.Reset(PS2::EE_EXT_RAM_SIZE, PS2::IOP_EXT_RAM_SIZE);
	CNamcoSys246Driver driver;
	try
	{
		driver.PrepareEnvironment(&vm, def);
		driver.Launch(&vm, def);
	}
	catch(const std::exception& e)
	{
		std::fprintf(stderr, "boot failed: %s\n", e.what());
		return 1;
	}
	std::printf("booted %s from %s\n", def.boot.c_str(), argv[1]);
	// ZEN1_PROBE_SCRIPT: "from-to:button,..." in tenths of a second, e.g. "400-405:select".
	struct Press { int from, to; PS2::CControllerInfo::BUTTON button; };
	std::vector<Press> script;
	if(const char* sc = std::getenv("ZEN1_PROBE_SCRIPT"))
	{
		static const std::map<std::string, PS2::CControllerInfo::BUTTON> names = {
		    {"up", PS2::CControllerInfo::DPAD_UP}, {"down", PS2::CControllerInfo::DPAD_DOWN},
		    {"left", PS2::CControllerInfo::DPAD_LEFT}, {"right", PS2::CControllerInfo::DPAD_RIGHT},
		    {"select", PS2::CControllerInfo::SELECT}, {"start", PS2::CControllerInfo::START},
		    {"square", PS2::CControllerInfo::SQUARE}, {"triangle", PS2::CControllerInfo::TRIANGLE},
		    {"circle", PS2::CControllerInfo::CIRCLE}, {"cross", PS2::CControllerInfo::CROSS}};
		std::stringstream ss(sc);
		std::string item;
		while(std::getline(ss, item, ','))
		{
			int a = 0, b = 0;
			char name[32] = {};
			if(std::sscanf(item.c_str(), "%d-%d:%31s", &a, &b, name) == 3 && names.count(name)) script.push_back({a, b, names.at(name)});
		}
	}
	auto* pad = dynamic_cast<CPH_Generic*>(vm.GetPadHandler());
	vm.Resume();
	for(int tenth = 1; tenth <= seconds * 10; ++tenth)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		if(pad)
		{
			std::map<int, bool> state;
			for(const auto& p : script) state[p.button] = state[p.button] || (tenth >= p.from && tenth < p.to);
			for(const auto& [b, on] : state) pad->SetButtonState(static_cast<PS2::CControllerInfo::BUTTON>(b), on);
		}
		if(tenth % 10) continue;
		const int s = tenth / 10;
		auto& ee = vm.m_ee->m_EE.m_State;
		auto& iop = vm.m_iop->m_cpu.m_State;
		auto* gs = vm.GetGSHandler();
		auto* h = dynamic_cast<CGSH_OpenGL_Headless*>(gs);
		std::printf("t=%2ds vblanks=%d flips=%d presented=%d lit=%ld EE pc=%08x IOP pc=%08x\n", s,
		            frames.load(), flips.load(), h ? h->presented.load() : -1, h ? h->lastLit.load() : -1L, ee.nPC, iop.nPC);
		std::fflush(stdout);
	}
	vm.Pause();
	vm.Destroy();
	return 0;
}
