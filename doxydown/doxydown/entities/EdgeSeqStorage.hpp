#pragma once

#include "Entities.hpp"
#include "FwdRef.hpp"

#include <list>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

template<entity T> class EdgeSeqStorage {
public:
  using value_t = FwdRef<T>;
  using storage_t = std::list<std::vector<value_t>>;
  using sequence_ref = storage_t::reference;
  using sequence_iter = storage_t::iterator;
  using const_view_t = std::remove_cvref_t<decltype(std::declval<const storage_t&>() | std::views::join)>;

  // initialize empty
  constexpr EdgeSeqStorage() = default;

  sequence_iter back_iter() {
    if (data.empty()) {
      _push_back_sequence();
    }
    return _back_iter();
  }

  sequence_iter back_new_iter() {
    if (data.empty() or not data.back().empty()) {
      _push_back_sequence();
    }
    return _back_iter();
  }

  const_view_t get_view() const {
    return data | std::views::join;
  }

  void erase_sequence(sequence_iter& it) {
    data.erase(it);
  }

  static inline const_view_t get_empty_view() {
    return EMPTY | std::views::join;
  }

  void clear() { data.clear(); }

private:
  inline static const storage_t EMPTY;

  void _push_back_sequence() {
    data.push_back(std::vector<value_t>());
  }

  sequence_iter _back_iter() {
    return std::prev(data.end());
  }

  storage_t data;
};
