#!/bin/bash

ip="10.51.11.137"

g++ VN.cpp
./a.out $ip 501 &
sleep 1
./a.out $ip 502 &
sleep 1
./a.out $ip 503 &
sleep 1
./a.out $ip 504 &
sleep 1
./a.out $ip 505 &