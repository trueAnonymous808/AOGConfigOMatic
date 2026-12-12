void udpNtrip()
{
#ifdef ARDUINO_TEENSY41
  // When ethernet is not running, return directly. parsePacket() will block when we don't
  if (!Ethernet_running)
  {
    return;
  }

  unsigned int packetLength = Eth_udpNtrip.parsePacket();
  
  if (packetLength > 0)
  {
    Eth_udpNtrip.read(Eth_NTRIP_packetBuffer, packetLength);
    if (!gnssBaudSearching()) SerialGPS->write(Eth_NTRIP_packetBuffer, packetLength);   // added: not while the receiver's speed is searched
  }
 #endif
}
