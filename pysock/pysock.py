#!/usr/bin/env python
# -*- coding: utf-8 -*-

import os
import time
import code # for keyboard interrupting
import json

import paho.mqtt.client as paho

import utils
import numpy as np
import matplotlib.pyplot as plt
import matplotlib.colors as colors


mqtt_id = 'server_receiver' # id must be unique, if not present - then generated on server
mqtt_host = '10.66.80.178'
mqtt_port = 1883
mqtt_keepalive = 60
mqtt_room = "/sensoroom"

# x_array = np.linspace(-np.pi, np.pi, 256, endpoint=True)
x_array = np.arange(32)
# y_array = np.cos(x_array)
# y_array = np.empty(32) * 0
y_array = np.arange(0,32)
x_axis = x_array
y_axis = y_array
line1 = None

def init_plot():
    # <matplot configuration
    global line1
    fig = plt.figure(figsize=(5, 5))
    fig.patch.set_facecolor('grey')
    plt.ion()  # set plot to animated
    line1, = plt.plot(x_axis, y_axis)
    plt.draw()
    plt.pause(0.1)

# MQTT callbacks
def on_connect(client, userdata, flags, rc):
    # rc - connection result
    print 'Connected to the broker'
    print 'CONNACK received with code %d' % (rc)

def on_publish(client, userdata, mid):
    print 'Message published'
    print 'mid: %s' % str(mid)

# The callback for when a PUBLISH message is received from the server.
def on_message(client, userdata, msg):
    global y_array
    global line1
    # print 'Message received'
    # print msg.topic+" "+str(msg.payload)
    print 'Message!'
    print str(msg.payload)
    # try:
    #     values = json.loads(msg.payload)
    # except ValueError as e:
    #     print 'Not a json'
    # try:
    #     nex_y = np.array(values)
    # except ValueError as e:
    #     print(e, values)
    # y_array = np.concatenate((y_array, nex_y), axis=0)[nex_y.shape[0]:]
    # print(line1, y_array)
    # line1.set_ydata(y_array)
    # plt.draw()
    # plt.pause(0.1)


def on_disconnect(client, userdata, rc):
    if rc != 0: print 'Unexpected disconnection'

def main():

    # Create MQTT client instance
    print 'Starting MQTT server..'
    mqtt_client = paho.Client(mqtt_id)
    # Callbacks setting
    mqtt_client.on_connect = on_connect
    mqtt_client.on_publish = on_publish
    mqtt_client.on_message = on_message
    mqtt_client.on_disconnect = on_disconnect
    # Attempt connecting to the broker
    mqtt_client.connect(host = mqtt_host, port = mqtt_port, keepalive = mqtt_keepalive)
    mqtt_client.subscribe(mqtt_room, 0)

    # init_plot()

    mqtt_client.loop_forever()

main()
