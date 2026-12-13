# COTA CBOR Dependency

TinyCBOR v0.6.0, commit d393c16f3eb30d0c47e6f9d92db62272f0ec4dc7,
https://github.com/intel/tinycbor . License preserved in vendor/LICENSE.
Vendor source files match upstream except removal of one extra EOF newline in
cbor.h and compilersupport_p.h. The provenance checker records both upstream
and local hashes and permits only this exact normalization. tinycbor-version.h
is a local build header with the pinned release constants.
Component-local Git attributes preserve vendor bytes across Windows checkouts.
Parser recursion is limited to 8. Only required parser, validation and encoder
objects are linked. COTA schema applies stricter field/size/order requirements.
