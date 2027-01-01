# To build
You need `cmake` to build VeGen. VeGen depends on LLVM, and therefore you will
also need the *same* compiler that you used to compile LLVM to build VeGen for ABI compatibility.
```bash
export CXX=<the same c++ compiler you used to build llvm>
mkdir build
cd build
cmake $path_to_vegen
```

# To use
After building VeGen, you can in principle use `vegen-clang` and `vegen-clang++` as a drop-in replacement for clang.

# Directory structure
`/gslp` (`gslp` stands for Generalized SLP) 
  contains the vectorization heuristic and the code generation implementation.
`/sema` contains the semantics handling logic.
`/gslp/target-sema` and `gslp/target-wrappers` contains the code generated from `/sema`.

# SmartNIC extension
Fork of [VeGen](https://github.com/ychen306/vegen). Replace gathers on annotated struct fields with calls to `smartnic_gather`.

```bash
Old LLVM is required for compiling vegen. (LLVM12)

brew install cmake micromamba
micromamba create -y -p ~/llvm12 -c conda-forge llvmdev=12.0.1 llvm-tools=12.0.1 clang=12.0.1
export PATH="$HOME/llvm12/bin:$PATH"
```

Build `vegen-clang` and `libGSLP.so`:
```bash
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_DIR="$HOME/llvm12/lib/cmake/llvm" \
  -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build-debug -j4
```

Build `SmartNIC.so`:
```bash
/usr/bin/clang++ -std=c++14 -fno-rtti -g -bundle -undefined dynamic_lookup \
  -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS \
  -I"$HOME/llvm12/include" smartNIC/Annotation.cpp -o SmartNIC.so
```

Test:
```bash
./build-debug/vegen-clang --target=x86_64-linux-gnu -march=skylake-avx512 \
  -Xclang -load -Xclang "$PWD/SmartNIC.so" \
  -O3 -S -emit-llvm test/smartNIC/test_fwdng.c -o out.ll
grep 'call void @smartnic_gather' out.ll
```
