#pragma once

namespace EGE {

//! 8-bits ANSI character.
typedef char _chara;
//! 16-bits UNICODE character.
typedef wchar_t _charw;
//! Signed 8-bits integer.
typedef signed char _tiny;
//! Signed 16-bits integer.
typedef signed short _short;
//! Signed 32-bits integer.
typedef signed int _int;
//! Unsigned 8-bits integer.
typedef unsigned char _byte;
//! Unsigned 16-bits integer.
typedef unsigned short _word;
//! Unsigned 32-bits integer.
//! @remark: Be careful, we use 'unsigned long' before, but the arm64 compile
//! will make it as 64-bits data type ! so here we use 'unsigned int' to replace
//! it.
typedef unsigned int _dword;
//! Signed 64-bits integer.
typedef signed long long _large;
//! Unsigned 64-bits integer.
typedef unsigned long long _qword;
//! Signed 32/64-bits integer, (Base on compiler, BE CAREFUL TO USE IT !!!)
typedef long _long;
//! 32-bits floating point number.
typedef float _float;
//! 64-bits floating point number.
typedef double _double;
//! Boolean value ( 8 Bits ), 0 indicates false, other values indicate true.
typedef bool _boolean;
//!	Boolean value ( 32 Bits ), Only use for return value of function.
typedef unsigned int _ubool_ret;
//! Any type.
typedef void _void;

//! Boolean value ( 32 Bits ), 0 indicates false, other values indicate true.
struct _ubool {
	_dword mValue;

	_ubool() {
	}
	_ubool(_boolean value) {
		mValue = value;
	}
	_ubool(_int value) {
		mValue = !!value;
	}
	_ubool(_dword value) {
		mValue = !!value;
	}
	_ubool(const _ubool& value) {
		mValue = value.mValue;
	}

	operator _boolean() const {
		return !!mValue;
	}

	_ubool& operator=(_boolean value) {
		mValue = value;
		return *this;
	}
	_ubool& operator&=(_boolean value) {
		mValue &= (_dword)value;
		return *this;
	}
	_ubool& operator|=(_boolean value) {
		mValue |= (_dword)value;
		return *this;
	}
	_ubool& operator^=(_boolean value) {
		mValue ^= (_dword)value;
		return *this;
	}
};

inline constexpr _dword _true = 1;
inline constexpr _dword _false = 0;
inline constexpr auto _null = nullptr;

} // namespace EGE
