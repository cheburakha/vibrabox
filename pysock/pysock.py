#!/usr/bin/env python
# -*- coding: utf-8 -*-

# COMMONS
import os
import time
import code # for keyboard interrupting
import json
# import serial
import utils

# MATPLOTLIB PART
import numpy as np
import matplotlib.pyplot as plt
import matplotlib.colors as colors

# x_array = np.linspace(-np.pi, np.pi, 256, endpoint=True)
x_array = np.arange(0, 1024, 2)
# y_array = np.cos(x_array)
# y_array = np.empty(32) * 0
y1_array = np.arange(-256, 256, 1)
y2_array = np.arange(-256, 256, 1)
x_axis = x_array
y1_axis = y1_array
y2_axis = y2_array
line1 = None

# MATPLOTLIB INIT
def init_plot():
    # <matplot configuration
    global line1, line2
    fig = plt.figure(figsize=(7, 7))
    fig.patch.set_facecolor('white')
    plt.ion()  # set plot to animated

    line1, = plt.plot(x_axis, y1_axis)

    line2, = plt.plot(x_axis, y2_axis)

    plt.draw()
    plt.pause(0.1)

# SOCKET PART
import socket
import sys

SOCK_HOST = ''
SOCK_PORT = 8080
SOCK_MTU  = 1500

# # MQTT PART
import paho.mqtt.client as paho

box1_sensors_topics = [
    "/neuroautomatica/esp-1D9A0591-CF88-4EBB-9F7A-DBF4A300D636/sensors/mpu9255_0_acc_fft",
    "/neuroautomatica/esp-1D9A0591-CF88-4EBB-9F7A-DBF4A300D636/sensors/mpu9255_1_acc_fft",
]

box2_sensors_topics = [
    "/neuroautomatica/esp-D50C689A-2ABD-4D02-8074-D93BD1E1ECD9/sensors/mpu9255_0_acc_fft",
    "/neuroautomatica/esp-D50C689A-2ABD-4D02-8074-D93BD1E1ECD9/sensors/mpu9255_1_acc_fft",
]

mqtt_id = 'server_receiver' # id must be unique, if not present - then generated on server
mqtt_host = 'localhost'
mqtt_oblako = '5.9.57.162'
mqtt_port = 1883
mqtt_keepalive = 60
mqtt_common_room = "/neuroautomatica/#"
# mqtt_common_room = "/neuroautomatica/esp-D50C689A-2ABD-4D02-8074-D93BD1E1ECD9/sensors/mpu9255_1"

# # MQTT callbacks
def on_connect(client, userdata, flags, rc):
  # rc - connection result
  print 'Connected to the broker'
  print 'CONNACK received with code %d' % (rc)

def on_publish(client, userdata, mid):
  print 'Message published'
  print 'mid: %s' % str(mid)

# The callback for when a PUBLISH message is received from the server.
def on_message(client, userdata, msg):
    global y1_array, y2_array
    global line1, line2

    # fft = extract_fft_array(data)
    output_array = []
    data = str(msg.payload)

    try:
        json_object  = json.loads(data)
        output_array = json_object['data']
        json_string = None

        if output_array : # or if len(output_array)
            print 'got data ready in %s:\n' % msg.topic + str(data)
            nex_y = np.array(output_array)


            if msg.topic == box1_sensors_topics[0]:
                y1_array = np.concatenate((y1_array, nex_y), axis=0)[nex_y.shape[0]:]
                # print(line1, y1_array)
                line1.set_ydata(y1_array)

            if msg.topic == box1_sensors_topics[1]:
                y2_array = np.concatenate((y2_array, nex_y), axis=0)[nex_y.shape[0]:]
                # print(line1, y1_array)
                line2.set_ydata(y2_array)


            plt.draw()
            plt.pause(0.1)

    except ValueError as e:
        print 'Not a json'
        print data


def on_disconnect(client, userdata, rc):
  if rc != 0: print 'Unexpected disconnection'

global_buffer_str = None


# HTTP PART
from BaseHTTPServer import BaseHTTPRequestHandler, HTTPServer

class S(BaseHTTPRequestHandler):
    def _set_headers(self):
        self.send_response(200)
        self.send_header('Content-type', 'text/html')
        self.end_headers()

    def do_GET(self):
        self._set_headers()
        self.wfile.write("<html><body><h1>hi!</h1></body></html>")

    def do_HEAD(self):
        self._set_headers()

    def do_POST(self):
        # Doesn't do anything with posted data
        self._set_headers()
        self.wfile.write("<html><body><h1>POST!</h1></body></html>")


def run(server_class=HTTPServer, handler_class=S, port=80):
    server_address = ('', port)
    httpd = server_class(server_address, handler_class)
    print 'Starting httpd...'
    httpd.serve_forever()


if __name__ == "__main__":
    from sys import argv

    if len(argv) == 2:
        run(port=int(argv[1]))
    else:
        run()


# MAIN APP PART
def extract_fft_array(socket_data):
    global global_buffer_str
    input_str = str(socket_data)

    json_string = None
    output_array = []

    start_symbol = "{"
    close_symbol = "}"

    ssp = input_str.index(start_symbol) # starting symbol position
    csp = input_str.index(close_symbol) # closing symbol position
    string_length = len(input_str)    # length of input string

    # If we have a full message in received string then form a json string to parse
    if ssp == 0 and csp != -1 and ssp < csp:
        json_string = input_str[ssp:csp]                    # form a ready json string
        global_buffer_str = input_str[csp+1:string_length]  # cut tailing string to buffer

    # Tail received data to bufferr
    elif global_buffer_str:
        input_str = global_buffer_str + input_str

    # If we have a json string ready
    if json_string:
        # Parse ready json string
        try:
            json_object  = json.loads(json_string)
            output_array = json_object['data_fft']
            json_string = None
        except ValueError as e:
            print 'Not a json'

    # if global_buffer_str:


    # # if no close symbol in received data
    # if close_symbol == -1 and global_buffer_str:
    #    global_buffer_str += input_str

    #    buffer_ssp = global_buffer_str.index(start_symbol)
    #    buffer_csp = global_buffer_str.index(close_symbol)

    #    # If buffer already has message
    #    if buffer_ssp != -1 and buffer_csp != -1 and ssp < csp:
    #       pass


    # # Find if incoming string has a full message
    # elif ssp != -1 and csp != -1 and ssp < csp:
    #    # If income data is exact message
    #    if ssp == 0 and csp == string_length:
    #       pass

    #    # Check if ending symbol is not the last one
    #    elif csp != string_length:
    #       # end = s.find('ZZZ', start)
    #       global_buffer_str = input_str[ssp:csp]


    #    global_buffer_str = '' # clear global buffer

    # elif global_buffer_str != '':

    #    input_str = global_buffer_str + input_str

    # else:
    #    global_buffer_str = input_str

    return output_array


def main():
    # Create MQTT client instance
    print 'Starting MQTT client..'
    mqtt_client = paho.Client(mqtt_id)
    # Callbacks setting
    mqtt_client.on_connect = on_connect
    mqtt_client.on_publish = on_publish
    mqtt_client.on_message = on_message
    mqtt_client.on_disconnect = on_disconnect
    # Attempt connecting to the broker
    mqtt_client.connect(host = mqtt_oblako, port = mqtt_port, keepalive = mqtt_keepalive)
    mqtt_client.subscribe(mqtt_common_room, 0)

    # Init matplotlib and draw graphics
    init_plot()
    mqtt_client.loop_forever()

    # # Create socket server instance
    # client_address = (SOCK_HOST, SOCK_PORT)
    # # Creating TCP/IP socket
    # sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    # sock.bind(client_address)
    # sock.listen(1)  # 1 is queue length
    # print 'socket binded'


    # conn, addr = sock.accept()
    # print 'connected:', addr
    # iterator = 0
    # while True:
    #    data = conn.recv(SOCK_MTU)
    #    if data:
    #       try:
    #          global y_array
    #          global line1

    #          # fft = extract_fft_array(data)
    #          output_array = []
    #          try:
    #             json_object  = json.loads(data)
    #             output_array = json_object['data_fft']
    #             json_string = None
    #          except ValueError as e:
    #             print 'Not a json'

    #          if output_array : # or if len(output_array)
    #             print 'got data ready:\n' + str(data)
    #             nex_y = np.array(output_array)
    #             y_array = np.concatenate((y_array, nex_y), axis=0)[nex_y.shape[0]:]
    #             # print(line1, y_array)
    #             line1.set_ydata(y_array)
    #             plt.draw()
    #             plt.pause(0.1)


    #       except ValueError as e:
    #         print 'Not a json'

    #    elif not data:
    #       print 'stopping..'
    #       break
        # conn.send(data.upper())

    # conn.close()

    # try:
    #   print >>sys.stderr, 'connection from', client_address

    #   # Receive the data in chunks and retransmit it
    #   while True:
    #      data = connection.recv(1024)
    #      print >>sys.stderr, 'received "%s"' % data
    #      if data:
    #        pass
    #        # print >>sys.stderr, 'sending data back to the client'
    #        # connection.sendall(data)
    #      else:
    #        print >>sys.stderr, 'no more data from', client_address
    #        break

    # finally:
    #   # Clean up the connection
    #   connection.close()


main()
