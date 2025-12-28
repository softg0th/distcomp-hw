cd build
rm events.log
cmake --build . --target lab-1-switch-algo -j 6
./lab-1-switch-algo -p 5 --mutexl