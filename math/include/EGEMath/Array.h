#pragma once

#include <initializer_list>
#include <vector>
#include "Types.h"

namespace EGE {

// The subset of the engine container used by the polygon and geometry APIs.
template <class T>
class Array {
	std::vector<T> data;

public:
	Array() = default;
	Array(std::initializer_list<T> items) : data(items) {}

	_dword Number() const { return static_cast<_dword>(data.size()); }
	_ubool IsEmpty() const { return data.empty(); }
	T* GetBuffer() { return data.data(); }
	const T* GetBuffer() const { return data.data(); }
	T& GetHeadElement() { return data.front(); }
	const T& GetHeadElement() const { return data.front(); }
	T& GetTailElement() { return data.back(); }
	const T& GetTailElement() const { return data.back(); }
	T& operator[](_dword index) { return data[index]; }
	const T& operator[](_dword index) const { return data[index]; }

	T& Append() { return data.emplace_back(); }
	_dword Append(const T& item) {
		data.push_back(item);
		return Number() - 1;
	}
	void RemoveByIndex(_dword index) {
		if (index < data.size()) data.erase(data.begin() + index);
	}
	void Clear(_ubool freeMemory = _false) {
		data.clear();
		if (freeMemory) std::vector<T>().swap(data);
	}
};

} // namespace EGE
