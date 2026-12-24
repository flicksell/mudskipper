export http_proxy=http://mud-offline.invalid:9 HTTP_PROXY=http://mud-offline.invalid:9 ALL_PROXY=http://mud-offline.invalid:9 all_proxy=http://mud-offline.invalid:9
type -a cmake; cat /etc/resolv.conf | grep -v "^#"; time getent hosts mud-offline.invalid
cmake -P tests/probe/dead.cmake
unset http_proxy HTTP_PROXY ALL_PROXY all_proxy
curl -fsSL https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-x86_64.tar.gz | tar xz -C /tmp
export http_proxy=http://mud-offline.invalid:9 HTTP_PROXY=http://mud-offline.invalid:9 ALL_PROXY=http://mud-offline.invalid:9 all_proxy=http://mud-offline.invalid:9
/tmp/cmake-4.5.1-linux-x86_64/bin/cmake -P tests/probe/dead.cmake
unset http_proxy HTTP_PROXY ALL_PROXY all_proxy
python3 tests/e2e/run.py --mud build/mud --file test_fetchcontent_declared.py -k test_a_popul --durations 9 -j 1
