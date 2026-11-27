#if !defined(SERVICE_MODE_API)
#define SERVICE_MODE_API

//? ------------------------------------------------------------------------------------------
//*! Mode API — one function, for the portal.
//*!
//*  services/wifi_portal.h is compiled BEFORE mode_manager.h (which owns `active_mode`,
//*  `DeviceMode` and `switch_mode()`), and an unscoped enum with no fixed underlying type
//*  cannot be forward-declared. So the console asks for a switch through this one
//*  declaration, and the implementation lives in mode_manager.h with everything it needs.
//? ------------------------------------------------------------------------------------------

// Save the requested mode and restart. `to_bluetooth` is the only direction the console
// offers: there is no console in Bluetooth mode, so the way back stays the triple-click.
void mode_request_switch(bool to_bluetooth);

#endif // SERVICE_MODE_API
