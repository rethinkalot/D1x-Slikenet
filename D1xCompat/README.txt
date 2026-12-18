D1xCompat: the source of D1x-SLikeNet 1.1 (the Redux 1.1 compatible build).

It is a copy of the D1x tree with the 1.1 changes: protocol 30005, no PIG hash in the join request,
plain UDP fallback, the SLikeNet only host option, one Enhanced Lighting checkbox, and Enhanced Turning,
the FOV slider, shield bubbles, smoke and heat shimmer removed.

To build it: copy the thirdparty folder from the repository root into D1xCompat, then build as for D1x
(cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release, then cmake --build build).
