#include "stdafx.h"
#include "ra_internal.h"

#ifdef RPCS3_RA_ENABLED

namespace rpcs3::ra
{
	// The DLL expects these exact values, so they can't come from the VM blocks.
	static constexpr u32 bank0_base = 0x00000000;
	static constexpr u32 bank0_size = 0x10000000;
	static constexpr u32 bank1_base = 0x10000000;
	static constexpr u32 bank1_size = 0x20000000;
	static constexpr u32 bank2_base = 0x30000000;
	static constexpr u32 bank2_size = 0x10000000;
	static constexpr u32 bank3_base = 0x40000000;
	static constexpr u32 bank3_size = 0x10000000;

#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	static u8 read_bank_byte(u32 base, u32 offset)
	{
		u8 byte = 0;
		vm::try_access(base + offset, &byte, 1, false);
		return byte;
	}

	static void write_bank_byte(u32 base, u32 offset, u8 value)
	{
		vm::try_access(base + offset, &value, 1, true);
	}

	// A range with nothing mapped reports 0 bytes, so the DLL leaves it out of captures.
	static u32 read_sparse_bank_block(u32 base, u32 offset, u8* buf, u32 size)
	{
		if (vm::try_access(base + offset, buf, size, false))
			return size;

		constexpr u32 page_size = 4096;

		bool any_mapped = false;
		for (u32 i = 0; i < size && !any_mapped; i += page_size)
		{
			any_mapped = vm::check_addr(base + offset + i, vm::page_readable, page_size);
		}

		if (!any_mapped)
			return 0;

		std::memset(buf, 0, size);
		for (u32 i = 0; i < size; i += page_size)
		{
			vm::try_access(base + offset + i, buf + i, std::min(page_size, size - i), false);
		}
		return size;
	}

	// The DLL only takes plain function pointers, so each bank gets its own instance.
	template <u32 Base>
	static unsigned char read_bank(unsigned int offset)
	{
		return read_bank_byte(Base, offset);
	}

	template <u32 Base>
	static void write_bank(unsigned int offset, unsigned char value)
	{
		write_bank_byte(Base, offset, value);
	}

	static unsigned int block_dense_bank0(unsigned int offset, unsigned char* buf, unsigned int size)
	{
		return vm::try_access(bank0_base + offset, buf, size, false) ? size : 0;
	}

	template <u32 Base>
	static unsigned int block_sparse_bank(unsigned int offset, unsigned char* buf, unsigned int size)
	{
		return read_sparse_bank_block(Base, offset, buf, size);
	}

	// The DLL drops its banks every time it identifies a game.
	void install_memory_banks()
	{
		HMODULE hDLL = GetModuleHandleW(L"RA_Integration-x64.dll");
		if (!hDLL)
		{
			ra_log.error("install_memory_banks: RA_Integration-x64.dll not loaded");
			return;
		}

		using RA_InstallMemoryBank_t = void (*)(int, unsigned char (*)(unsigned int), void (*)(unsigned int, unsigned char), int);
		using RA_InstallMemoryBankBlockReader_t = void (*)(int, unsigned int (*)(unsigned int, unsigned char*, unsigned int));

		auto fn_install = reinterpret_cast<RA_InstallMemoryBank_t>(GetProcAddress(hDLL, "_RA_InstallMemoryBank"));
		auto fn_block = reinterpret_cast<RA_InstallMemoryBankBlockReader_t>(GetProcAddress(hDLL, "_RA_InstallMemoryBankBlockReader"));
		auto fn_clear = reinterpret_cast<void (*)()>(GetProcAddress(hDLL, "_RA_ClearMemoryBanks"));

		// Passing false lets this run while the emulator is still booting.
		Emu.CallFromMainThread([fn_install, fn_clear, fn_block]()
		{
			if (fn_install)
			{
				if (fn_clear)
					fn_clear();

				fn_install(0, read_bank<bank0_base>, write_bank<bank0_base>, static_cast<int>(bank0_size));
				fn_install(1, read_bank<bank1_base>, write_bank<bank1_base>, static_cast<int>(bank1_size));
				fn_install(2, read_bank<bank2_base>, write_bank<bank2_base>, static_cast<int>(bank2_size));
				fn_install(3, read_bank<bank3_base>, write_bank<bank3_base>, static_cast<int>(bank3_size));
			}
			else
			{
				ra_log.error("install_memory_banks: _RA_InstallMemoryBank not found in the DLL");
			}

			if (fn_block)
			{
				fn_block(0, block_dense_bank0);
				fn_block(1, block_sparse_bank<bank1_base>);
				fn_block(2, block_sparse_bank<bank2_base>);
				fn_block(3, block_sparse_bank<bank3_base>);
			}
		},
		nullptr, false);
	}
#endif

	u32 read_memory(u32 address, u8* buffer, u32 num_bytes, rc_client_t* /*client*/)
	{
		if (vm::try_access(address, buffer, num_bytes, false))
			return num_bytes;

		const u32 b1 = bank1_base, b2 = bank2_base, b3 = bank3_base;
		const u32 e1 = b1 + bank1_size, e2 = b2 + bank2_size, e3 = b3 + bank3_size;
		if ((address >= b1 && address < e1) ||
			(address >= b2 && address < e2) ||
			(address >= b3 && address < e3))
		{
			std::memset(buffer, 0, num_bytes);
			return num_bytes;
		}

		return 0;
	}
} // namespace rpcs3::ra

#endif
