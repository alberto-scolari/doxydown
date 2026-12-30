#pragma once

#include "Entities.hpp"
#include "FwdRef.hpp"
#include "GroupEntity.hpp"
#include "RootEntity.hpp"

#include <iterator>
#include <queue>
#include <ranges>
#include <unordered_set>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>


template<entity T>
// requires (not std::same_as<T, RootEntity> and not std::same_as<T, GroupEntity>)
class EdgeStorage {
public:
  using children_storage_t = std::unordered_set<FwdRef<T>>;
  using view_t = decltype(std::views::all(std::declval<const children_storage_t&>()));

  static_assert(std::ranges::view<view_t>);

  void insert(const FwdRef<RootEntity>&, const FwdRef<T>& child) {
    root_edges.insert(child);
  }

  void insert(const FwdRef<GroupEntity>& group, const FwdRef<T>& child) {
    group_edges[group].insert(child);
  }

  void insert(const FwdRef<T>& parent, const FwdRef<T>& child) {
    edges[parent].insert(child);
  }

  view_t get_children_view(const FwdRef<RootEntity>&) const {
    return std::views::all(root_edges);
  }

  view_t get_children_view(const FwdRef<GroupEntity>& parent) const {
    if (auto it = group_edges.find(parent); it != group_edges.cend()) {
      return std::views::all(it->second);
    } else {
      return std::views::all(EMPTY);
    }
  }

  view_t get_children_view(const FwdRef<T>& parent) const {
    if (auto it = edges.find(parent); it != edges.cend()) {
      return std::views::all(it->second);
    } else {
      return std::views::all(EMPTY);
    }
  }

  const children_storage_t& get_root_edges() const noexcept {
    return root_edges;
  }

  const auto& get_group_edges() const noexcept {
    return group_edges;
  }

  const auto& get_edges() const noexcept {
    return edges;
  }

protected:
  inline static const children_storage_t EMPTY;
  children_storage_t root_edges;
  std::unordered_map<FwdRef<GroupEntity>, children_storage_t> group_edges;
  std::unordered_map<FwdRef<T>, children_storage_t> edges;

public:

  class iter_t {
    const EdgeStorage<T>& storage;

    using range0_t = children_storage_t;
    using range1_t = decltype(std::views::values(storage.group_edges) | std::views::join);
    using range2_t = decltype(std::views::values(storage.edges) | std::views::join);

    using it0_t = decltype(std::ranges::begin(std::declval<const range0_t&>()));
    using it1_t = decltype(std::ranges::begin(std::declval<const range1_t&>()));
    using it2_t = decltype(std::ranges::begin(std::declval<const range2_t&>()));

    std::variant<range0_t, range1_t, range2_t> current_range;
    std::variant<it0_t, it1_t, it2_t> current_it;

    template<typename IT>
    requires (std::same_as<IT, it1_t> or std::same_as<IT, it2_t>)
    bool advance_to_type() {
      if constexpr (std::same_as<IT, it1_t>) {
        auto r = std::views::values(storage.group_edges) | std::views::join;
        current_range = r;
        auto b = std::ranges::begin(r);
        current_it = b;
        return not (b != std::ranges::end(r));
      } else {
        static_assert(std::same_as<IT, it2_t>);
        auto r = std::views::values(storage.edges) | std::views::join;
        current_range = r;
        auto b = std::ranges::begin(r);
        current_it = b;
        return false;
      }
    }

  public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = const FwdRef<T>;
    using difference_type = std::ptrdiff_t;
    using pointer = const FwdRef<T>*;
    using reference = const FwdRef<T>&;

    iter_t(const EdgeStorage<T>& _storage): storage(_storage),
      current_range(storage.root_edges),
      current_it(std::ranges::begin(storage.root_edges)) {
        if (storage.root_edges.empty()) {
          advance_to_type<it1_t>();
        }
        if (not storage.group_edges.empty()) {
          return;
        }
        advance_to_type<it2_t>();
      }

    iter_t& operator++() {
      struct {
        iter_t& self;
        bool operator()(it0_t& it) {
          auto& r = std::get<range0_t>(self.current_range);
          if (it != std::ranges::end(r)) {
            ++it;
          }
          if (it != std::ranges::end(r)) {
            return false;
          } else {
            return self.advance_to_type<it1_t>();
          }
        }

        bool operator()(it1_t& it) {
          auto& r = std::get<range1_t>(self.current_range);
          if (it != std::ranges::end(r)) {
            ++it;
          }
          if (it != std::ranges::end(r)) {
            return false;
          } else {
            return self.advance_to_type<it2_t>();
          }
        }

        bool operator()(it2_t& it) {
          // in debug, fail if over
          ++it;
          return false;
        }
      } visitor{*this};
      while(std::visit(visitor, current_it)) {}
      return *this;
    }

    value_type operator*() const {
      return std::visit([]<typename U>(const U& it) {return *it; }, current_it);
    }

    pointer operator->() const {
      return std::visit([](const auto& it) {return &(*it); }, current_it);
    }

    bool operator!=(const std::default_sentinel_t&) const {
      return
        current_range.index() == std::variant_size_v<decltype(current_it)> - 1
        and (
          not (std::get<it2_t>(current_it)
          != std::ranges::end(std::get<range2_t>(current_range))
          )
        );
    }

    bool operator==(const std::default_sentinel_t& t) const {
      return this->operator!=(t);
    }
  };

  using iterator = iter_t;
  using const_iterator = iter_t;

  iterator begin() const { return iterator{*this}; }
  std::default_sentinel_t end() const noexcept { return std::default_sentinel; }

  const_iterator cbegin() const { return iterator{*this}; }
  std::default_sentinel_t cend() const noexcept { return std::default_sentinel; }

  void clear() {
    root_edges.clear();
    group_edges.clear();
    edges.clear();
  }
};


template<entity T> class CountEdgeStorage: protected EdgeStorage<T> {
public:

  using view_t = EdgeStorage<T>::view_t;

  void insert(const FwdRef<RootEntity>&, const FwdRef<T>& child) {
    this->root_edges.insert(child);
    increment_count(child);
  }

  void insert(const FwdRef<GroupEntity>& group, const FwdRef<T>& child) {
    this->group_edges[group].insert(child);
    increment_count(child);
  }

  void insert(const FwdRef<T>& parent, const FwdRef<T>& child) {
    this->edges[parent].insert(child);
    increment_count(child);
  }

  std::vector<FwdRef<T>> evacuate_subgraph(const EdgeStorage<T>& subgraph) {
    std::vector<FwdRef<T>> deleted;
    std::queue<FwdRef<T>> leaves;

    auto roots_deleter = [&](const std::unordered_set<FwdRef<T>>& subg,
      std::unordered_set<FwdRef<T>>& glob) {
      for(const auto& e: subg) {
        leaves.push(e);
        std::size_t& file_count = entity_counts.at(e);
        if (file_count == 1) {
          glob.erase(e);
          entity_counts.erase(e);
          deleted.push_back(e);
        } else {
          --file_count;
        }
      }
    };

    roots_deleter(subgraph.get_root_edges(), this->root_edges);
    for(const auto& [group, edges]: subgraph.get_group_edges()) {
      roots_deleter(edges, this->group_edges.at(group));
    }

    while(not leaves.empty()) {
      const FwdRef<T> e = leaves.front();
      leaves.pop();

      // remove leaves
      if (auto it = subgraph.get_edges().find(e); it != subgraph.get_edges().cend()) {
        roots_deleter(it->second, this->edges.at(e));
      }
    }
    return deleted;
  }

  void clear() {
    entity_counts.clear();
    this->EdgeStorage<T>::clear();
  }

private:
  // number of files storing it
  std::unordered_map<FwdRef<T>, std::size_t> entity_counts;

  void increment_count(const FwdRef<T>& e) {
    (entity_counts.try_emplace(e, 0).first->second)++;
  }
};
