#!/usr/bin/env python
# -*- coding: utf-8 -*-

import os
import time
import socket
import code # for keyboard interrupting

# Unix Sockets
sock = socket.socket()

host = ''               # empty for listening on all interfaces
port_number = 5123      # opening port number
queue_max_length = 1    # first awaiting will be already rejected
read_length = 1024      # 1 kb


def handle_cycle(conn):
	while True:
		data = conn.recv(read_length)
		if not data:
			break
		conn.send(data.upper())
	conn.close()

def main():
	print 'Starting socket server on port %s...' % port_number
	try:
		# Reserve port for our process
		sock.bind((host, port_number))
		# Start listening on our socket
		sock.listen(queue_max_length)
		conn, addr = sock.accept()
		print 'connected:', addr

		handle_cycle(conn)

		# keyboard interruptions handler
		# code.interact(local=locals())
	except Exception as e:
		print 'Error,\n%s' % e


main()
