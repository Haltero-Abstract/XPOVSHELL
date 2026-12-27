// RICKMUR.POV - hommage RICK3D (niveau Hyde Park) pour POV-Ray 2.2 Falcon
// Mur de blocs metalliques rivetes, hublot rectangulaire a damier bleu, tuyaux,
// passerelle et le heros du jeu en boites (cape bleue, tunique rouge) - ecran titre.
// Syntaxe POV-Ray 2.2 : pas de #include, couleurs en red/green/blue.
// Rendu conseille : +W320 +H200 (right <1.6,0,0>). Plus de 25 objets :
// bounding slabs actifs (ou +MB100 pour les couper).

// ---- Textures ----
#declare T_Sol = texture { pigment { checker color red 0.32 green 0.3 blue 0.36 color red 0.22 green 0.2 blue 0.26 scale 1 } finish { ambient 0.25 diffuse 0.7 } }   // sol en damier sombre
#declare T_Tunique = texture { pigment { color red 0.8065 green 0.1587 blue 0.129 } finish { ambient 0.35 diffuse 0.65 } }   // heros : tunique rouge
#declare T_Chausse = texture { pigment { color red 0.3548 green 0.254 blue 0.1613 } finish { ambient 0.35 diffuse 0.65 } }   // heros : chausses
#declare T_Peau = texture { pigment { color red 1 green 0.7778 blue 0.6452 } finish { ambient 0.35 diffuse 0.65 } }   // heros : visage et mains
#declare T_Manche = texture { pigment { color red 0.7097 green 0.127 blue 0.0968 } finish { ambient 0.35 diffuse 0.65 } }   // heros : manches rouges
#declare T_Cuir = texture { pigment { color red 0.5161 green 0.3016 blue 0.129 } finish { ambient 0.35 diffuse 0.65 } }   // heros : ceinture et besace
#declare T_Cheveux = texture { pigment { color red 1 green 0.8413 blue 0.1613 } finish { ambient 0.35 diffuse 0.65 } }   // heros : cheveux jaunes
#declare T_Oeil = texture { pigment { color red 0.0323 green 0.0317 blue 0.0323 } finish { ambient 0.35 diffuse 0.65 } }   // heros : oeil
#declare T_Cape = texture { pigment { color red 0.1613 green 0.3175 blue 0.8387 } finish { ambient 0.35 diffuse 0.65 } }   // heros : cape bleue
#declare T_Botte = texture { pigment { color red 0.1935 green 0.1587 blue 0.129 } finish { ambient 0.35 diffuse 0.65 } }   // heros : bottes

// ---- Camera : recul pour laisser le haut libre (titre), format 320x200 ----
camera {
  location <3.5, 4.4, -18>
  direction <0, 0, 1.5>
  up <0, 1, 0>
  right <1.6, 0, 0>
  look_at <0, 4.4, 0>
}

// ---- Lumieres : principale en haut a gauche, appoint bleute a droite ----
light_source { <-5, 13, -12> color red 1 green 1 blue 1 }
light_source { <10, 5, -6> color red 0.35 green 0.35 blue 0.45 }



// ---- Sol ----
plane { <0, 1, 0>, 0
  texture { T_Sol }
}

// Le heros : coordonnees en CENTIMETRES (entiers), remis a l'echelle du monde par scale 0.01
union {
  box { <-21, 167, 83>, <21, 271, 125> texture { T_Manche } }
  box { <-125, 63, -83>, <-62, 313, 83> texture { T_Cape } }
  box { <-42, 42, 21>, <21, 125, 83> texture { T_Chausse } }
  box { <-42, 0, 21>, <42, 42, 83> texture { T_Botte } } // Gauche
  box { <-21, 0, -83>, <63, 42, -21> texture { T_Botte } } //Droite
  box { <-62, 125, -83>, <63, 313, 83> texture { T_Tunique } }
  box { <-83, 313, -104>, <63, 333, 104> texture { T_Cape } }
  box { <-62, 167, -104>, <69, 188, 104> texture { T_Cuir } } //Ceinture
  // box { <42, 125, -125>, <83, 188, -62> texture { T_Cuir } } // Besace
  box { <-21, 42, -83>, <42, 125, -21> texture { T_Chausse } }
  box { <-42, 333, -62>, <63, 438, 63> texture { T_Peau } }
  box { <-62, 438, -62>, <63, 500, 63> texture { T_Cheveux } }
  box { <-62, 354, -62>, <-21, 438, 63> texture { T_Cheveux } }
  box { <-21, 167, -125>, <21, 271, -83> texture { T_Manche } }
  box { <63, 375, -42>, <68, 396, -21> texture { T_Oeil } }
  box { <63, 375, 21>, <68, 396, 42> texture { T_Oeil } }
  bounded_by { box { <-140, 0, -140>, <140, 505, 140> } }
  scale <0.01, 0.01, 0.01>   // cm -> unites de la scene
  rotate <0, 30, 0>
  translate <0, 0, -2.6>
}
