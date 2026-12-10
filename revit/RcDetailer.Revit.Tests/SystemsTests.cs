using System.Linq;
using RcDetailer.Revit.Exchange;
using Xunit;

namespace RcDetailer.Revit.Tests
{
    public sealed class SystemsTests
    {
        // The systems part of an rcd.result/1 document: a pile cap on a pile with a ground beam,
        // and a lift pit (base and two of its walls shown).
        private const string Result = @"{""schema"":""rcd.result/1"",""systems"":[
            {""element"":""CAP"",""externalId"":""u1"",""system"":""PiledFoundation"",""role"":""PileCap"",""recognisedBy"":""Mapping"",""why"":""'*pile cap*'""},
            {""element"":""PILE"",""externalId"":""u2"",""system"":""PiledFoundation"",""role"":""Pile"",""recognisedBy"":""Geometry"",""why"":""slender, under CAP""},
            {""element"":""GB"",""externalId"":""u3"",""system"":""PiledFoundation"",""role"":""GroundBeam"",""recognisedBy"":""Geometry"",""why"":""meets pile cap CAP""},
            {""element"":""BASE"",""externalId"":""u4"",""system"":""LiftPit"",""role"":""LiftPitBase"",""recognisedBy"":""Geometry"",""why"":"""",""instance"":""LP1""},
            {""element"":""W1"",""externalId"":""u5"",""system"":""LiftPit"",""role"":""LiftPitWall"",""recognisedBy"":""Tag"",""why"":""'LiftPitWall'"",""instance"":""LP1""}]}";

        [Fact]
        public void ReadsTheRecognisedSystems()
        {
            var result = Json.ReadResult(Result);
            Assert.Equal(5, result.Systems.Count);
            Assert.Equal("u1", result.Systems[0].ExternalId);
            Assert.Equal("LP1", result.Systems[4].Instance);
            Assert.Null(result.Systems[0].Instance);
        }

        [Fact]
        public void SummarisesEachSystem()
        {
            var lines = Systems.Describe(Json.ReadResult(Result).Systems);
            Assert.Equal(2, lines.Count);
            Assert.Equal("PiledFoundation: 1 PileCap, 1 Pile, 1 GroundBeam (by mapping 1, geometry 2)", lines[0]);
            Assert.Equal("LiftPit x1: 1 LiftPitBase, 1 LiftPitWall (by geometry 1, tag 1)", lines[1]);
        }

        [Fact]
        public void SendsTypeNameTagAndDesignDefault()
        {
            var model = new ModelDto();
            model.Elements.Add(new ElementDto { Id = "A", Kind = "Beam", TypeName = "GB: 300x600", SystemTag = "GroundBeam" });
            model.Elements.Add(new ElementDto { Id = "B", Kind = "Beam" });
            model.Beams.Add(new BeamDto { Id = "GB1", ElementId = "A", DesignDefault = true });
            var json = Json.Write(model);
            Assert.Contains(@"""systemTag"": ""GroundBeam""", json);
            Assert.Contains(@"""designDefault"": true", json);
            Assert.Single(json.Split("typeName").Skip(1));  // left out when null
            var back = Json.ReadModel(json)!;
            Assert.Equal("GB: 300x600", back.Elements[0].TypeName);
            Assert.True(back.Beams[0].DesignDefault);
        }
    }
}
