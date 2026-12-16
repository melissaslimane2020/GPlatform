#pragma once
#include "StackArena.hpp"
namespace Engine { class ArenaScope final { StackArena* arena_{}; StackArena::Marker marker_{}; public: explicit ArenaScope(StackArena& a)noexcept:arena_(&a),marker_(a.mark()){} ArenaScope(const ArenaScope&)=delete; ArenaScope& operator=(const ArenaScope&)=delete; ArenaScope(ArenaScope&& o)noexcept:arena_(o.arena_),marker_(o.marker_){o.arena_=nullptr;} ~ArenaScope(){if(arena_)arena_->rewind(marker_);} void release()noexcept{arena_=nullptr;} }; }
