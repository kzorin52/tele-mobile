#pragma once

#include <dlfcn.h>
#include <mach-o/getsect.h>
#include <malloc/malloc.h>
#include <sys/ucontext.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <span>

namespace Platform::WidgetHelper::Machine {

extern "C" {
extern char CodeStart __asm("section$start$__TEXT$__widget_text");
extern char CodeEnd __asm("section$end$__TEXT$__widget_text");
extern char DataStart __asm("section$start$__DATA$__widget_data");
extern char DataEnd __asm("section$end$__DATA$__widget_data");
extern char BssStart __asm("section$start$__DATA$__widget_bss");
extern char BssEnd __asm("section$end$__DATA$__widget_bss");
}

[[nodiscard]] inline bool IsSandboxCode(uintptr_t address) {
	return (address >= uintptr_t(&CodeStart))
		&& (address < uintptr_t(&CodeEnd));
}

[[nodiscard]] inline std::span<const char> FindMemoryLibrary() {
	auto info = Dl_info();
	auto size = 0ul;
	const auto code = dladdr(reinterpret_cast<void*>(&memcpy), &info)
		? getsegmentdata(
			static_cast<const mach_header_64*>(info.dli_fbase),
			"__TEXT",
			&size)
		: nullptr;
	return { reinterpret_cast<const char*>(code), size };
}

[[nodiscard]] inline bool RunsSandboxCode(
		void *context,
		std::span<const char> memoryLibrary) {
	const auto &state = static_cast<ucontext_t*>(context)->uc_mcontext->__ss;
#ifdef __arm64__
	const auto pc = uintptr_t(__darwin_arm_thread_state64_get_pc(state));
	const auto caller = uintptr_t(__darwin_arm_thread_state64_get_lr(state));
#else // __arm64__
	const auto pc = uintptr_t(state.__rip);
	const auto caller = *reinterpret_cast<const uintptr_t*>(state.__rsp);
#endif // __arm64__
	const auto library = uintptr_t(memoryLibrary.data());
	return IsSandboxCode(pc)
		|| ((pc >= library)
			&& (pc < library + memoryLibrary.size())
			&& IsSandboxCode(caller));
}

[[nodiscard]] inline std::array<std::span<char>, 2> Statics() {
	return { {
		{ &DataStart, size_t(&DataEnd - &DataStart) },
		{ &BssStart, size_t(&BssEnd - &BssStart) },
	} };
}

} // namespace Platform::WidgetHelper::Machine
