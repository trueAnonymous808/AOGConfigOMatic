void udpNtrip()
{
#ifdef ARDUINO_TEENSY41
  // When ethernet is not running, return directly. parsePacket() will block when we don't
  if (!Ethernet_running)
  {
    return;
  }

  unsigned int packetLength = Eth_udpNtrip.parsePacket();
  
  // changed: read in pieces of the buffer's size (a datagram longer than the buffer overran it)
  while (packetLength > 0)
  {
    unsigned int n = packetLength > sizeof(Eth_NTRIP_packetBuffer) ? sizeof(Eth_NTRIP_packetBuffer) : packetLength;
    int got = Eth_udpNtrip.read(Eth_NTRIP_packetBuffer, n);
    if (got <= 0) break;
    if (!gnssBaudSearching()) SerialGPS->write(Eth_NTRIP_packetBuffer, got);   // added: not while the receiver's speed is searched
    packetLength -= got;
  }
 #endif
}
