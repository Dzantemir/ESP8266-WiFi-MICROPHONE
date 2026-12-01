#ifndef TX_STALL_H
#define TX_STALL_H

/* Detect the ESP8266 ROM data-TX wedge: sendto() returns success, RX still
 * works, association stays up, but esf_buf frames are never recycled onto
 * the air. esp_wifi_stop()/start() does not clear that state.
 * Call from any task. Restarts the chip when a stall is confirmed. */
void tx_stall_poll(void);

#endif /* TX_STALL_H */
