package com.blashted.unorecomp.setup;
/** Pure matching rules for one pending Setup->game task handoff. */
final class SetupTaskHandoff {
 static final String EXTRA="UNO_SETUP_HANDOFF";
 static final long MAX_AGE_MS=180000L;
 static boolean tokenValid(String token){return token!=null && token.matches("[0-9a-f]{32}");}
 static boolean matches(String expected,String received,int task,int candidate,long started,long now,boolean paused){
  return paused&&task>=0&&task==candidate&&tokenValid(expected)&&expected.equals(received)
      &&started>=0&&now>=started&&now-started<=MAX_AGE_MS;
 }
}
