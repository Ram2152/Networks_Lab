#!/bin/bash

ip="127.0.0.1"

g++ VN2.cpp
./a.out $ip 10001 &
sleep 1
./a.out $ip 10002 &
# sleep 1
# ./a.out $ip 10003 &