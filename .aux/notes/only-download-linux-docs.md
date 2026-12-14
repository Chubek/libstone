git clone -n --depth=1 --filter=tree:0 https://github.com/torvalds/linux
cd linux
git sparse-checkout set --no-cone /Documentation
git checkout
