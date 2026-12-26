PR025 1 //speed command source to internal multi-segment

//driver changes these settings in order to operate the drive
PR098 // sets 1 to start, sets 0 to stop
PR137 // Sets the rpm. -3500 to +3500, negative to reverse
PR136 to 0 //Coast to a stop when disabled or on alarm
PR164 to 0 //Coast to a stop on e-stop
PR100 to -15 //DI1 is the e-stop input, normally-closed contact
