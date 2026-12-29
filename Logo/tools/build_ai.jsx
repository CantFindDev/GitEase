// Opens the capybara master SVG, turns its named groups into nested layers, hides the unused variants and saves an .ai file.
#target illustrator

var FOLDER = new File($.fileName).parent.parent.fsName + "/";
var SHOWN = { "Background_Squircle": 1, "Water_Squircle": 1, "Tile_Blue": 1, "Water_Blue": 1, "TileSq_Blue": 1, "WaterSq_Blue": 1, "TileSt_Blue": 1, "WaterSt_Blue": 1, "Eyes_Calm": 1, "Mouth_Neutral": 1, "Item_Sprout": 1 };

/** Moves every named group of a layer into a sublayer of the same name, back to front so stacking is kept. */
function groupsToLayers(layer) {
    var groups = [];
    for (var i = layer.groupItems.length - 1; i >= 0; i--) {
        if (layer.groupItems[i].parent == layer && layer.groupItems[i].name !== "") {
            groups.push(layer.groupItems[i]);
        }
    }
    for (var g = 0; g < groups.length; g++) {
        var sub = layer.layers.add();
        sub.name = groups[g].name;
        while (groups[g].pageItems.length > 0) {
            groups[g].pageItems[groups[g].pageItems.length - 1].move(sub, ElementPlacement.PLACEATBEGINNING);
        }
        groups[g].remove();
        groupsToLayers(sub);
    }
}

/** Hides every variant layer that is not one of the shown defaults. */
function hideUnused(layer) {
    for (var i = 0; i < layer.layers.length; i++) {
        var name = layer.layers[i].name.replace(/ /g, "_");
        if (/^(Background|Tile|TileSq|TileSt|Water|WaterSq|WaterSt|Eyes|Mouth|Item)_/.test(name) && !SHOWN[name]) {
            layer.layers[i].visible = false;
        }
        hideUnused(layer.layers[i]);
    }
}

/** Shows everything so hidden imports can be moved, then reports how many items the document holds. */
function showAll(doc) {
    for (var i = 0; i < doc.pageItems.length; i++) {
        doc.pageItems[i].hidden = false;
    }
    return doc.pageItems.length;
}

function main() {
    app.userInteractionLevel = UserInteractionLevel.DONTDISPLAYALERTS;
    var doc = app.open(new File(FOLDER + "gitease-capybara-master.svg"));
    var count = showAll(doc);
    var root = doc.layers[0];
    root.name = "GitEase Capybara";
    groupsToLayers(root);
    var png = new ExportOptionsPNG24();
    png.artBoardClipping = true;
    png.horizontalScale = 150;
    png.verticalScale = 150;
    doc.exportFile(new File(FOLDER + "ai-check-all-visible.png"), ExportType.PNG24, png);
    hideUnused(root);
    doc.exportFile(new File(FOLDER + "ai-check-default.png"), ExportType.PNG24, png);
    var old = new File(FOLDER + "gitease-capybara.ai"); if (old.exists) { old.remove(); } var options = new IllustratorSaveOptions();
    options.pdfCompatible = true;
    doc.saveAs(new File(FOLDER + "gitease-capybara.ai"), options);
    var names = [];
    for (var i = 0; i < root.layers.length; i++) {
        names.push(root.layers[i].name + "(" + root.layers[i].layers.length + ")");
    }
    doc.close(SaveOptions.DONOTSAVECHANGES);
    return "items=" + count + " layers=" + names.join(", ");
}

main();
