import type { Info } from './client';

// What a mask can do, decided in one place. Trust what the mask reports about its board;
// use a build number only for what no reply states. A null answer means "yes"; otherwise
// it is the reason, worded for the owner. New app features add their rule here.
export type Feature = 'sleep' | 'radioHold' | 'bluetoothControl';

/** The oldest firmware whose routes were checked against this app. */
export const OLDEST_BUILD = 64;
/** The `protocol` number in /api/info this app was written for. */
export const PROTOCOL = 1;

const needsBuild = (build: number) => (i: Info) =>
  (i.build >= build ? null : `Needs firmware build ${build} or newer. This mask has ${i.build ? `build ${i.build}` : 'an older one'}.`);

const RULES: Record<Feature, (i: Info) => string | null> = {
  sleep: needsBuild(OLDEST_BUILD),
  radioHold: needsBuild(67),
  // Control over Bluetooth runs beside the audio link, which does not fit without PSRAM.
  // No firmware has it yet; one that does must list "ble" in its features.
  bluetoothControl: (i) => {
    if (!i.psram) return 'Needs a board with PSRAM. This one has none.';
    return i.features.includes('ble') ? null : 'Needs newer firmware.';
  },
};

export const whyNot = (info: Info, feature: Feature): string | null => RULES[feature](info);

/** A warning when the app and the mask are too far apart to promise anything, else null. */
export function mismatch(i: Info): string | null {
  if (i.protocol > PROTOCOL) return 'This mask is newer than the app. Update the app; some controls may not work.';
  if (i.build < OLDEST_BUILD) return `This mask's firmware is older than build ${OLDEST_BUILD}. Update the mask; some controls may not work.`;
  return null;
}
