#!/bin/bash

ip="10.34.149.206"

g++ VN.cpp
./a.out $ip 10001 &
sleep 1
./a.out $ip 10002 &
sleep 1
./a.out $ip 10003 &
sleep 1
./a.out $ip 10004 &
sleep 1
./a.out $ip 10005 &
sleep 1
./a.out $ip 10006