// Copyright 2026 Google LLC.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Local compatibility shim: LiteRT's LITERT_NO_ABSL C++ API uses std::span,
// but SailfishOS 5.x ships Qt5 built for C++17. Span is only a non-owning
// pointer/size view passed to the stable LiteRT C API, so the C++17 build can
// use this minimal equivalent without changing the runtime ABI.
#ifndef THIRD_PARTY_ODML_LITERT_LITERT_CC_LITERT_COMPAT_SPAN_H_
#define THIRD_PARTY_ODML_LITERT_LITERT_CC_LITERT_COMPAT_SPAN_H_

#include <cstddef>
#include <iterator>
#include <type_traits>

namespace litert {
namespace compat {

template <typename T>
class Span {
public:
    using element_type = T;
    using value_type = std::remove_cv_t<T>;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using pointer = T*;
    using const_pointer = const T*;
    using reference = T&;
    using const_reference = const T&;
    using iterator = T*;
    using const_iterator = const T*;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    constexpr Span() noexcept = default;

    template <typename U,
              typename = std::enable_if_t<std::is_convertible<U*, pointer>::value>>
    constexpr Span(U* data, size_type size) noexcept
        : data_(data), size_(size) {}

    template <typename Container,
              typename = std::enable_if_t<std::is_convertible<
                  decltype(std::declval<Container>().data()), pointer>::value>>
    constexpr Span(Container&& container) noexcept
        : Span(container.data(), container.size()) {}

    template <std::size_t N>
    constexpr Span(value_type (&array)[N]) noexcept : Span(array, N) {}

    constexpr pointer data() const noexcept { return data_; }
    constexpr size_type size() const noexcept { return size_; }
    constexpr size_type size_bytes() const noexcept {
        return size_ * sizeof(value_type);
    }
    constexpr bool empty() const noexcept { return size_ == 0; }

    constexpr reference operator[](size_type index) const noexcept {
        return data_[index];
    }
    constexpr reference front() const noexcept { return data_[0]; }
    constexpr reference back() const noexcept { return data_[size_ - 1]; }

    constexpr iterator begin() const noexcept { return data_; }
    constexpr iterator end() const noexcept { return data_ + size_; }
    constexpr const_iterator cbegin() const noexcept { return data_; }
    constexpr const_iterator cend() const noexcept { return data_ + size_; }
    constexpr reverse_iterator rbegin() const noexcept {
        return reverse_iterator(end());
    }
    constexpr reverse_iterator rend() const noexcept {
        return reverse_iterator(begin());
    }
    constexpr const_reverse_iterator crbegin() const noexcept {
        return const_reverse_iterator(cend());
    }
    constexpr const_reverse_iterator crend() const noexcept {
        return const_reverse_iterator(cbegin());
    }

private:
    pointer data_ = nullptr;
    size_type size_ = 0;
};

}  // namespace compat
}  // namespace litert

#endif  // THIRD_PARTY_ODML_LITERT_LITERT_CC_LITERT_COMPAT_SPAN_H_
